# Airport Control Tower – Final Report

> Group 18 · Project B5 · OS Lab (BSCSev-V-B) · 19 December 2026
> Member 1 Mavia Chaudhary (242809) · Member 2 Muhammad Khubaib (242806) · Member 3 Anzar Shah (242824)
> Repository: github.com/mavia6786/airport-control-tower

*Reading guide.* Chapter 2 (Module 1) is complete and was verified by running it. Chapters 3 and 4
(Modules 2 and 3) were **written from the code in the repository** so that the report has all chapters;
Member 2 and Member 3 must read their chapter and correct it before submission. Statements about
what is missing are marked "open".

<<<pagebreak>>>

# 1. System design

An airport control tower simulator that runs on one Linux machine. Controllers queue flights in a Qt
window; each flight's route is split into leg segments that are tracked in parallel from a simulated
radar feed, checked with SHA-256 and merged into the final flight record that clears the flight. Radar
data comes from a local "mock radar feed" folder at a throttled speed, so no network or real aircraft
data is needed.

![Architecture: three modules, four FIFOs, one Qt window](img/architecture.png){width=16}

| Module | Member | Role | Child process (fork + exec) | Key mechanism |
|---|---|---|---|---|
| M2 Queue Manager | Khubaib | admits flights, shares radio bandwidth | `flightparse` | SJF vs Priority + aging, SIGALRM token bucket |
| M1 Radar Tracking Engine | Mavia | tracks route legs | `legtrack` × N | FCFS vs Round Robin, SIGCHLD reaper |
| M3 Inspector & Merger | Anzar | verifies, merges, clears | `sha256sum` | FIFO vs LRU buffer pool, SIGUSR1 = inspect now |

Data flow (all FIFOs are in `/tmp`):

| FIFO | From → To | Data |
|---|---|---|
| `atc_flights` | M2 → M1 | flight id, callsign, route size, priority, bandwidth share (KB/s) |
| `atc_legdone` | M1 → M3 | flight id, leg no., temp file path, expected checksum |
| `atc_retry` | M3 → M1 | flight id, bad leg no. (re-track) |
| `atc_cleared` | M3 → M2 | flight id, CLEARED / REJECTED (frees the runway slot) |

All modules sit in one Qt main window (`app/main.cpp`). A SIGINT / SIGTERM handler closes the window;
the M1 tab then sends SIGINT to its engine, which stops its children, closes its pipes, removes the FIFOs it
created, reaps its children and deletes partial files.

<<<pagebreak>>>

# 2. Module 1 – Radar Tracking Engine (Mavia Chaudhary, 242809)

Source: `module1-242809/` (about 2 000 lines of C and shell), `app/` (Qt tab), `xv6/` + `patches/member1.patch`.

## 2.1 What it does

For every admitted flight the engine reads one record from `/tmp/atc_flights`, creates the mock radar
feed `radar_feed/<flight>.feed` (64-byte text records, 256 records = 16 KB per leg), splits the route into N
legs and starts one `legtrack` child per leg. A child copies its byte range of the feed into a temporary
leg file, throttled to the flight's bandwidth share, and reports progress on a pipe. When a leg is finished the
engine writes `flight leg tempfile sha256 nlegs` to `/tmp/atc_legdone`. If M3 finds a bad leg it writes
`flight leg` to `/tmp/atc_retry` and the leg is tracked again. A leg whose child dies abnormally is re-queued
from the last confirmed byte, up to three times.

## 2.2 M1 – Processes (fork + exec, waitpid)

* `launch()` does `fork()` and `execl("legtrack", ...)`; the child first clears the signal mask, joins the
  flight's process group, and connects its stdout to the pipe.
* Each flight owns a tiny *sentinel* child (fork without exec, only `pause()`), which is the leader of the
  flight's process group. Reason: a group disappears when its last member exits; with the sentinel `killpg`
  always has a target.
* All children are reaped with `waitpid(-1, WNOHANG)` in the SIGCHLD handler. At shutdown the engine waits
  until `reaped_total == forks_total`; the log line `SHUTDOWN done 5 5` shows it (tested: no zombies).

## 2.3 M2 – IPC (pipe and FIFO)

* **Pipe** `legtrack → engine`: lines `P <bytes done in this leg>` after every 1 KB chunk; read by the
  progress-reader thread with `poll()`.
* **FIFO** `/tmp/atc_flights` (in): `id callsign legs priority bandwidth` (specification) or `id service_time
  tokens` (what M2's `ops_manager` writes today, mapped to legs = service time, bandwidth = tokens × 32 KB/s).
  The same FIFO also carries `HOLD id`, `RESUME id`, `DIVERT id` (extra feature).
* **FIFO** `/tmp/atc_legdone` (out) and `/tmp/atc_retry` (in). M1 creates both, opens them `O_RDWR |
  O_NONBLOCK` (so opening never blocks when the peer is not there) and unlinks what it created.

## 2.4 M3 – Signals

| Signal | Handler | What it does |
|---|---|---|
| SIGCHLD | `on_sigchld` | loops `waitpid(-1, WNOHANG)`; decides *done* (exit 0) or *failed* (other exit code or killed by a signal); wakes that leg's watcher thread with `sem_post` (async-signal-safe) |
| SIGINT, SIGTERM | `on_sigint` | sets `stop_flag`; the main thread then runs the clean shutdown |
| SIGPIPE | ignored | a dead reader must not kill the engine |

`sigprocmask` is used while the threads are started: SIGINT, SIGCHLD, SIGTERM are blocked, the threads
inherit the blocked set, and then the main thread unblocks them. So only the main thread ever runs a handler.
A child that ends before the dispatcher has stored its pid is parked in an *orphan table* by the handler and
claimed by the dispatcher afterwards (compare-and-swap), so a status is never lost or delivered twice.

## 2.5 M4 – Threads (one with a non-default attribute)

| Thread | Role |
|---|---|
| dispatcher | takes a free radar track (semaphore), picks the next queued leg, forks and execs `legtrack` |
| progress-reader | `poll()`s all child pipes, updates the progress of the legs |
| watcher, one per leg slice | **created detached** with `pthread_attr_setdetachstate(PTHREAD_CREATE_DETACHED)`; waits for the SIGCHLD result of its child, then marks the leg done / re-queues it / gives up, frees the track |
| listeners (3) | `atc_flights`, `atc_retry`, stdin commands (all with `poll` and a 150 ms timeout so they notice shutdown) |
| main | handlers, idle detection, clean shutdown |

## 2.6 M5 – Synchronization

* **Semaphore `track_sem` = 4**: at most four radar tracks run at the same time. The dispatcher takes
  it before launching and the watcher gives it back when the child has ended (test T7 sees exactly 4).
* **Mutex `tbl`** protects the flight / leg table and the ready queue; a condition variable wakes the
  dispatcher when a leg is queued or a flight is resumed. Order of locks: `tbl` first, then the output
  mutex `out_mtx`; no code takes them in the other order.
* The reaper tables (`ws[]`, `orph[]`) are lock-free on purpose: they are written by a signal handler.

## 2.7 M6 – FCFS vs Round Robin (fixed KB quantum)

Rule (`atc_m1.h`, used by the engine **and** by the simulation):

```c
long slice_bytes(int policy, long remaining, long quantum) {
    if (policy == POLICY_RR && remaining > quantum) return quantum;   /* cut at the quantum */
    return remaining;                                                  /* FCFS: whole leg   */
}
```

A "time slice" is one `legtrack` child that copies at most `slice` bytes and exits; under Round Robin the
leg returns to the back of the ready queue with its new offset. The same offset is the resume point after
a crash. The experiment (`sched_sim.c`) models four radar tracks, random leg sizes of 4-16 KB with a fixed
seed (40 trials per point), a per-track rate of 16 KB/s and the **measured** cost of one fork + exec (51 ms on
the development machine) for every slice.

![M6: x = legs per flight (2-32); left y = average leg waiting time, right y = time until a leg first runs](img/m6_m1_graph.png)

| legs per flight | FCFS wait (ms) | RR 4 KB wait (ms) | FCFS first run (ms) | RR first run (ms) |
|---|---|---|---|---|
| 8 | 380 | 625 | 329 | 151 |
| 16 | 1013 | 1640 | 962 | 452 |
| 32 | 2330 | 3856 | 2278 | 1054 |

**Reading of the result.** Round Robin has the *larger* average waiting time here, because every extra
slice costs a fork + exec and the legs have similar sizes. What it buys is a *shorter response time*: with
32 legs a leg first runs after about 1.05 s instead of 2.28 s, because no leg can hold a track for its whole
length. FCFS is the better default; RR is the better choice when the first bytes of every leg matter early.

## 2.8 M7 – GUI (Qt): the "Radar Legs" tab

The tab runs `radar_engine` as a child process (`QProcess`), sends it commands on stdin and draws its `EV`
lines. Components: radar scope (rotating beam, blips that move to the centre as legs finish), route map
(one lane per flight, one segment per leg, plane at the progress point), **one progress card per leg** with
state colour (QUEUED amber, RUNNING cyan, DONE green, FAILED red, HELD ice blue, DIVERTED violet),
Track / Retry / Hold / Resume / Divert / Hold all / Resume all buttons, policy and speed controls, KPI
cards (radar tracks gauge 0-4, legs finished, flights tracked, failures, average leg wait, flights held), event
log, the two experiment charts, and a diagram of the FIFOs between the modules with live message counters.
An "Effects" button lowers the animation cost for a slow virtual machine.

![Radar Legs tab while tracking (radar scope, route map, KPI cards, one card per leg)](img/gui_running.png)

![A running legtrack child was killed with kill -9: leg failure counted, leg re-queued, the flight still completes](img/gui_kill9.png)

![Flight FL903 on hold (killpg SIGSTOP): its legs are shown in ice blue and make no progress](img/gui_hold.png)

![Event log: every engine event with a timestamp](img/gui_log.png)

![Links between the modules: FIFO state and message counters](img/gui_links.png)

## 2.9 xv6 – `setpriority(int pid, int level)`

Files (`patches/member1.patch`): `proc.h` (field `priority`, levels 0-10, default 5), `proc.c`
(`scheduler`, `setpriority`, `fork` inherits, `allocproc` sets the default), `syscall.h/.c`, `sysproc.c`,
`user.h`, `usys.S`, `defs.h`, `prio_test.c`, `Makefile`. System call number 22 (Member 2 should use 23,
Member 3 24).

Scheduler: under `ptable.lock` it finds the highest level among RUNNABLE processes, then scans the process
table circularly, starting after the process that ran last, and runs the first RUNNABLE process of that
level – so equal levels share the CPU round robin. `setpriority(0, level)` changes the caller; it returns -1
for a level outside 0-10 or an unknown pid.

Test `prio_test` forks three CPU-bound children with levels 2, 5, 9. Result in QEMU (`make qemu CPUS=1`):

```
prio_test: finish order  1st=high  2nd=medium  3rd=low
prio_test: PASS (strict order high, medium, low)
```

With two CPUs high and medium run side by side, so the test then only requires that the low level
finishes last (it printed `1st=medium 2nd=high 3rd=low` – PASS, "low finished last").

## 2.10 Test cases of Module 1 (`make test`, 9 cases, 39 checks, all pass)

| Case | Specification | Result |
|---|---|---|
| T1 | track 1 flight in 8 legs: 8 legtrack children start and finish, record complete, no zombies | 8 starts, 8 done, 8 legs verified by `sha256sum`, merged record = original, no zombies, exit code 0 |
| T2 | `kill -9` one legtrack child mid-track | `LEG_FAIL ... signal9`, `LEG_REQUEUE`, flight record still completes |
| T3 | flip one byte in a leg log (M3 side) | mismatch found, `atc_retry` message, leg tracked again, final record correct |
| T4 | Ctrl+C during tracking | exit code 0, no children, no zombies, `atc_legdone` and `atc_retry` removed, partial files deleted, forked = reaped |
| T5 | Hold / Resume / Divert | children really stopped (state T), no progress while held, one process group, Divert kills the group and deletes temp legs, resumed flight completes |
| T6 | Round Robin | a 16 KB leg with 4 KB quantum = 4 slices, 16 children for 4 legs, record correct |
| T7 | semaphore | never more than 4 legtrack at once (saw 4) |
| T8 | both flight record formats on `atc_flights` | accepted, both merged correctly |
| T9 | Hold / Resume / Divert lines on `atc_flights` | accepted (this is how M2 can drive the extra feature) |

T3 and the merge checks use `tests/m3_stub_inspector`, a **test double of Member 3** (it runs `sha256sum`
as a child, merges the legs, answers on `atc_retry`). It exists only so that M1 can be tested before the real
M3 inspector is plugged in; it is not part of Module 3.

## 2.11 Limits

Timing numbers were taken under WSL1, where `fork` is slow; rerun `make experiments` in the VM before the
demo. The real Member 3 inspector is not in the repository yet.

<<<pagebreak>>>

# 3. Module 2 – Arrival Queue & Radio Bandwidth (Muhammad Khubaib, 242806)

*Written from the code in `m2_gates/` – Member 2 to review and correct.*

`m2_gates/ops_manager.c` loads `flight_schedule.txt` through a child process (the program `fork`s and
`exec`s itself with `--parser`; the records come back over a pipe and the child is reaped with `waitpid`).
It admits flights with **Shortest Job First** or **Priority + aging** (emergency flights first), limited by
**three runway slots** (semaphore `runway_sem`) and a **radio token bucket**: `setitimer` raises `SIGALRM`
every 100 ms, the handler sets a flag and a timer thread refills a token; a flight costs two tokens. The
shared state is protected by `queue_mutex`. An admitted flight is written to `/tmp/atc_flights` as
`id service_time tokens`; `/tmp/atc_cleared` is read and `CLEARED` / `REJECTED` frees the slot. Flights can
be held, resumed or diverted (states HOLD, WAITING, DIVERTED) from the command line.

![M6 (from m2_gates): SJF vs Priority + aging, jobs 5-50 against average waiting time](img/m2_graph.png){width=11}

Open items from the specification: custom stack size thread, admission and GUI-command threads, unlink of the
FIFOs at exit, EPIPE handling when M1 is gone (the FIFO is opened read-write), Queue tab with flight table / Add /
Remove / bandwidth slider and gauge, xv6 `setquota` + `quota_test`, GUI Hold / Resume / Divert buttons.

<<<pagebreak>>>

# 4. Module 3 – Inspector & Clearance (Anzar Shah, 242824)

*Written from the code in `m3_weather/` – Member 3 to review and correct.*

`m3_weather/weather_mgr.c` is a weather manager and slot allocator: a child `wxgen` (fork + exec, pipe, reaped
with `waitpid`) produces weather states, SIGUSR1 changes the weather, SIGINT exits and unlinks its FIFOs,
two allocator threads and a detached logger thread work on a request queue protected by a semaphore and mutexes.
`slot_exp.c` compares First-Fit and Best-Fit.

![Experiment of m3_weather: First-Fit vs Best-Fit](img/m3_graph.png){width=11}

Open items from the specification (the Inspector & Clearance module): the `sha256sum` child, the reader of
`atc_legdone`, writers of `atc_retry` and `atc_cleared`, merge in order, FIFO vs LRU buffer pool (frames 2-16
against page faults), SIGUSR1 = "Inspect now", the Inspect & Clear tab, xv6 `getexittime` + `exit_test`, and the
M3 part of the extra feature (`sigprocmask` during the final merge, delete temp legs on Divert). Until then the
interface is exercised by M1's test double.

<<<pagebreak>>>

# 5. Integration

All modules run inside one Qt window; the FIFOs above connect them. A real integration run was made with the
**unmodified `m2_gates/ops_manager`**, the new engine and the test double of M3 (`tools/integration_m2_m1.sh`):

```
[M2] Loaded 5 flights.
[M2] Flight FL101 sent to M1.   [M2] Flight FL202 sent to M1.   [M2] Flight FL303 sent to M1.
[M2] FL101: CLEARED. Runway slot released.      <- only now FL404 is admitted (3 slots)
[M2] Flight FL404 sent to M1.   ... FL505 ...   all five CLEARED
EV FLIGHT_TRACKED FL101 5 legs ... FL202 3 ... FL303 7 ... FL404 4 ... FL505 6      (25 legs, 4 tracks)
STUB MERGED FL101 0dcf2fe2... MATCH_ORIGINAL   (... same for the other four flights)
```

Never more than three flights were active (M2's semaphore), never more than four legtrack children
(M1's semaphore), and every merged record has the same SHA-256 as the original radar feed.

Shutdown: Ctrl+C in the terminal of the window (or the Stop button) → SIGINT to the engine → children stopped
with `killpg`, all reaped, `atc_legdone` / `atc_retry` unlinked, partial leg files deleted (test T4).

Open for the group: M3's real inspector, M2's Hold / Resume / Divert writing to `atc_flights`, M2 / M3 unlink
of their FIFOs at exit.

<<<pagebreak>>>

# 6. Extra feature – Flight Control: Hold, Resume and Divert by process group

New mechanism: process groups (`setpgid`, `killpg`) with SIGSTOP / SIGCONT, and signal sets (`sigprocmask`).

| Part | Member | State |
|---|---|---|
| all legtrack children of a flight in one process group, `killpg` for SIGSTOP / SIGCONT / SIGTERM | 1 | done (`do_hold`, `do_resume`, `do_divert`, tests T5, T9) |
| GUI buttons (Hold / Resume / Divert per flight, Hold all) in the Queue tab, Holding / Diverted states, give a held flight's bandwidth to the others | 2 | states exist in `ops_manager.c`; buttons and hand-over open; M1's tab already has the buttons |
| block SIGINT / SIGUSR1 with `sigprocmask` during the final merge; on Divert delete temp legs and the partial record | 3 | open (M1 already deletes its own temp legs on Divert) |

*Hold* = `killpg(pgid, SIGSTOP)` and the dispatcher stops launching new slices of that flight. *Resume* =
`killpg(SIGCONT)`. *Divert* = `killpg(SIGTERM)` then `SIGCONT` (a stopped process dies only after it is continued),
queue entries removed, temp legs deleted.

![Experiment: x = legs per flight (4-64); left y = time until the whole flight is held; right y = time in the signalling calls](img/extra_pgroup_graph.png)

Result: the signalling calls cost about half with `killpg` (64 legs: 0.147 ms against 0.322 ms, one system call
against 64). The time until every child is actually stopped is almost equal (0.48 ms against 0.51 ms at 64
legs), because it is dominated by the kernel stopping the processes, not by the number of `kill` calls.

<<<pagebreak>>>

# 7. Build, run, test

```bash
sudo apt install -y build-essential cmake git qtbase5-dev python3-matplotlib qemu-system-x86
make            # all modules and build/atc_gui
make run        # the Qt window
make test       # Module 1 tests
cd xv6 && make qemu CPUS=1     # then type: prio_test
```

Full instructions: `README.md`.

# 8. Contribution of each member

| Member | Contribution (from the proposal and the repository) |
|---|---|
| Mavia Chaudhary (242809) | Module 1: `radar_engine`, `legtrack`, SHA-256, tests, M6 and extra-feature experiments, the Radar Legs tab and the shared Qt window (`app/`), xv6 `setpriority` and `prio_test`, top-level build files, README, M1 audit and this report's structure. Earlier commits (Dec 9-18) contain the first runway-based version of M1 that this work replaces. |
| Muhammad Khubaib (242806) | Module 2 (`m2_gates/`): arrival queue, SJF vs Priority + aging, token bucket, runway slots, schedule parser child, FIFO to M1, clearance reader, Hold / Resume / Divert states, experiment and graph, GUI gates tab, build check workflow. |
| Anzar Shah (242824) | `m3_weather/`: weather manager with child `wxgen`, FIFOs, SIGUSR1 / SIGINT handlers, allocator and logger threads, First-Fit vs Best-Fit experiment. The Inspector & Clearance module of the specification is open. |

Non-merge commits on `main` on 19 December 2026 (`git shortlog -sn --no-merges`): Khubaib 15 (+3 as khubaibktk),
Anzar 3 (11 counting every branch), Mavia 9 (+1 as mavia6786) – plus the new Module 1 commits after the push.
