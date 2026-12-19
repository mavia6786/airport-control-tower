# Module 1 – Radar Tracking Engine (Member 1: Mavia Chaudhary, 242809)

Splits each flight's route into N legs, runs one tracker process per leg, follows progress,
re-queues failed legs and reports every finished leg to M3.

```
M2 --atc_flights--> [ radar_engine ] --atc_legdone--> M3
                        |  ^   ^                         |
        fork+exec,pipe  |  |   '------ atc_retry --------'
                        v  |
                    legtrack x N      (mock radar feed: radar_feed/<flight>.feed)
```

## Files

| File | What it is |
|---|---|
| `radar_engine.c` | the engine (all threads, the SIGCHLD reaper, FIFOs, flight control) |
| `legtrack.c` | child process, one per leg slice: copies bytes of the feed, throttled, progress on a pipe |
| `sha256.c/.h` | SHA-256 (FIPS 180-4) used for the expected checksum of every leg |
| `atc_m1.h` | constants and the dispatch rule `slice_bytes()` shared by the engine and the simulation |
| `sched_sim.c`, `tools/plot_m6.py` | M6 experiment, FCFS vs Round Robin |
| `pg_exp.c`, `tools/plot_pgroup.py` | extra-feature experiment, killpg vs one signal per child |
| `tests/run_all.sh` | the test cases (`make test`) |
| `tests/m3_stub_inspector.c` | **test double** of Member 3 (hashes with `sha256sum`, merges, answers on `atc_retry`) |

## How each requirement of the specification is met

| Spec item | Where |
|---|---|
| M1 Processes (fork + exec, waitpid) | `launch()` forks and `execl`s `legtrack` per leg slice; the SIGCHLD handler reaps with `waitpid(-1, WNOHANG)`; at shutdown the engine waits until `reaped == forked` |
| M2 IPC (pipe + FIFO) | pipe `legtrack → engine` (`P <bytes>` lines, read by `progress_reader`); FIFO `atc_legdone` out, `atc_retry` in, `atc_flights` in |
| M3 Signals | `on_sigchld` (WNOHANG, marks done/failed), `on_sigint` (clean exit), SIGPIPE ignored, `sigprocmask` while the threads start |
| M4 Threads (one non-default attribute) | `dispatcher`, `progress_reader`, FIFO listeners, stdin thread, and one **detached** `watcher` per leg slice (`PTHREAD_CREATE_DETACHED`) |
| M5 Sync | semaphore `track_sem` = 4 parallel radar tracks; mutex `tbl` = leg table (plus condition variable for the ready queue) |
| M6 Algorithm | FCFS vs Round Robin with a fixed KB quantum (`slice_bytes`); experiment x = legs per flight 2-32, y = average leg waiting time |
| M7 GUI | `app/radartab.h`: progress card per leg, state colours, Track / Retry buttons (+ radar scope, route map, charts) |
| xv6 | `setpriority(int pid, int level)`: `xv6/` + `patches/member1.patch`, test `prio_test` |
| Extra feature (M1 part) | one process group per flight (`setpgid`), `killpg` with SIGSTOP / SIGCONT / SIGTERM |

## Design notes (for the viva)

* **Round Robin without stopping processes.** A leg is a byte range of the feed. Under FCFS the
  child copies the whole leg; under Round Robin the child copies at most one quantum, exits, and
  the leg goes to the back of the ready queue with its new offset (`done`). So a "time slice" is one
  fork + exec, and the same offset is the resume point after a crash.
* **Why a sentinel per flight.** A process group disappears when its last member exits, and a
  leg slice may end before the next one starts. Each flight therefore owns a tiny group leader
  (a forked child that only `pause()`s). All its legtrack children join that group, so `killpg`
  always has a target. It is killed when the flight is tracked or diverted.
* **Race between fork and SIGCHLD.** A very short child could end before the dispatcher has
  stored its pid. The handler parks such pids in an `orphan` table; `launch()` registers the pid
  and then claims the orphan entry. Both paths use a compare-and-swap so a status is delivered once.
* **Only the main thread takes signals.** All worker threads block SIGINT / SIGCHLD; the main
  thread runs the handlers and the clean-shutdown code.
* **Resume point.** A failed leg is re-queued from the last confirmed byte (`prog`), up to 3 times.
* **Hold / Resume / Divert.** `HOLD` = `killpg(SIGSTOP)` and the dispatcher skips the flight's
  queued legs; `RESUME` = `killpg(SIGCONT)`; `DIVERT` = `killpg(SIGTERM)` + `SIGCONT`, queue entries
  removed, temp legs deleted. Commands come from the GUI (stdin) or from M2 (lines on `atc_flights`).

## Commands (stdin of `radar_engine`, also what the GUI sends)

```
TRACK <id> <legs> [bandwidthKBps] [priority] [callsign]
HOLD <id> | RESUME <id> | DIVERT <id> | HOLDALL | RESUMEALL
RETRY <id> <leg>
POLICY FCFS | POLICY RR [quantumKB]
SPEED <x>          (simulation speed, 1.0 = bandwidth share in KB/s as given)
STATUS | QUIT
```

Events printed on stdout (one line each, prefix `EV `): `READY ADMIT LEG_QUEUE LEG_START
LEG_PROGRESS LEG_SLICE LEG_DONE LEG_FAIL LEG_REQUEUE LEG_ABORT LEG_RETRY LEG_DIVERTED
FLIGHT_TRACKED HOLD RESUME DIVERT POLICY SPEED REJECT WARN SHUTDOWN`.

## Build, run, test

```bash
make                     # radar_engine, legtrack, sched_sim, pg_exp, tests/m3_stub_inspector
./radar_engine           # then type:  TRACK FL901 8 64     (Ctrl+C to stop)
make test                # 9 test cases / 39 checks
make experiments         # sched_sim, pg_exp, then the two plots (python3-matplotlib needed)
```
