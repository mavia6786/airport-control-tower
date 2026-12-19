# Module 1 audit – the old `m1_runway` code against the specification

Specification: *Project Specification Document, Project B5 Airport Control Tower, 26 Nov 2026* and
*OS Lab Semester Project Instructions*. Member 1 = **M1 Radar Tracking Engine** (Mavia Chaudhary, 242809).

## 1. What the repository contained before this work

`m1_runway/` was a **runway-slot controller**: three hard-coded flights, one runway semaphore,
`flight.c` printing `APPROACH / ON_RUNWAY / CLEARED`, a FIFO `/tmp/atc_landed`, and a Qt tab
(`gui/runwaytab.h`). It was a different design from the specification's *Radar Tracking Engine*.

## 2. Requirement by requirement

| # | Specification (M1 column) | Old `m1_runway` | Now (`module1-242809`) |
|---|---|---|---|
| Feature | split each flight's route into N legs, one tracker per leg, follow progress, retry failed legs | 3 fixed flights, no legs, no retry | route split into 1-64 legs; `legtrack` per leg slice; progress; failed leg re-queued from its last byte (max 3 tries) |
| M1 Processes | `legtrack` child per leg, fork + exec, copies its record range from the mock radar feed at its bandwidth share, all reaped with `waitpid` | child `flight` (prints three lines); no feed | `legtrack` copies bytes of `radar_feed/<flight>.feed`, throttled to the flight's KB/s share; reaped by the SIGCHLD handler (`waitpid` WNOHANG) |
| M2 IPC | pipe `legtrack → engine`; FIFO `/tmp/atc_legdone` engine → M3 | pipe for text lines; FIFO `/tmp/atc_landed` (not in the spec) | pipe with `P <bytes>` progress lines; FIFOs `atc_flights` (in), `atc_legdone` (out), `atc_retry` (in) |
| M3 Signals | SIGCHLD reaps ended legtrack (WNOHANG) and marks the leg done **or failed**; SIGINT stops children, exits cleanly | SIGCHLD marked every exit as done (a killed child counted as finished); SIGINT ok | handler distinguishes exit 0 / non-zero / killed by signal; SIGINT shutdown: stop children, reap, unlink FIFOs, delete partial files |
| M4 Threads | dispatcher; progress-reader; per-leg watchers created **detached** | dispatcher, reader, detached watchers (existed) | same roles, plus FIFO listeners and a command thread; watcher is detached (`PTHREAD_CREATE_DETACHED`) |
| M5 Sync | semaphore = max parallel radar tracks (**4**); mutex = leg table | semaphore = 1 runway; mutex on a 3-entry table | `track_sem` = 4; `tbl` mutex protects the flight / leg table and the ready queue |
| M6 Algorithm | **FCFS vs Round Robin (fixed KB quantum)** dispatching legs; x = legs per flight 2-32, y = average leg waiting time (ms) | FCFS vs Priority; x = flights 5-50; simulation separate from the controller | FCFS vs Round Robin with a KB quantum, same `slice_bytes()` rule in the engine and in `sched_sim.c`; x = 2-32 legs, y = average waiting time (plus response time) |
| M7 GUI | Radar Legs tab: a progress bar per leg, state colours, Track / Retry buttons | tab parsed `LEG_PROGRESS` lines that the controller never printed; Hold / Resume buttons had no handler; Retry wrote a file to `/tmp/atc_retry` with `QFile` (creates a plain file if the FIFO is missing) | full tab: leg cards with progress bars and state colours, Track / Retry / Hold / Resume / Divert, radar scope, route map, charts, FIFO diagram; driven by the real engine |
| xv6 | `setpriority(int pid, int level)`, scheduler runs the RUNNABLE process with the highest level, equal levels round robin, test `prio_test` | none | done (`xv6/`, `patches/member1.patch`), boots in QEMU, `prio_test` passes |
| Extra feature, M1 part | all legtrack children of a flight in one process group (`setpgid`), `killpg` for SIGSTOP / SIGCONT / SIGTERM; experiment legs 4-64 vs hold time | `group_control.c`, a stand-alone demo with 3 separate programs, not part of the controller | integrated in the engine (one group per flight), GUI buttons, FIFO commands from M2, experiment `pg_exp.c` |
| Data flow | M2 → M1 `atc_flights`; M1 → M3 `atc_legdone`; M3 → M1 `atc_retry` | none of the three | all three, tested |
| Test cases (M1) | track 1 flight in 8 legs, no zombies; `kill -9` one legtrack child, leg re-queued, record still completes | none | `tests/run_all.sh` T1, T2 |
| Group test cases | 3 flights × 6 legs; Ctrl+C: no zombies, FIFOs removed, partial files deleted | none | GUI "3 × 6 legs"; T4 |

## 3. Defects in the old code that are gone

* any child exit was treated as success (`done[i] = 1`), including a killed child;
* the GUI and the controller spoke different protocols, so the live view never updated;
* Hold / Resume buttons had no `connect()`;
* `QFile("/tmp/atc_flights")` opened with `WriteOnly` creates a regular file when nobody has made the FIFO;
* the experiment was a stand-alone model of a different algorithm than the one named in the specification.

## 4. Results

* `make test` (Ubuntu 20.04 under WSL): **9 test cases, 39 checks, all pass**, repeated three times.
* Integration with the real, unmodified `m2_gates/ops_manager` and the M3 stand-in: 5 flights (25 legs),
  never more than 3 flights active, every merged record equal to the original feed (SHA-256), M2 logged
  `CLEARED. Runway slot released.` five times.
* xv6 boots in QEMU; `prio_test` prints `finish order 1st=high 2nd=medium 3rd=low` with one CPU
  and passes "low finishes last" with two CPUs.
* M6 experiment: Round Robin does **not** reduce the average waiting time (each extra slice costs one
  fork + exec); it does reduce the time until a leg first runs (response time) by about half at 32 legs.
  That is the honest result and the one to explain in the viva.
* Extra experiment: `killpg` needs half the time in the signalling calls (one system call against N);
  the time until every child is actually stopped is almost the same for both, because it is dominated
  by the kernel stopping the processes.

## 5. Limits of what was verified

* Built and run on Ubuntu 20.04 (WSL1) with Qt 5.12. The Qt window was run with the `offscreen`
  platform and screenshots were taken; nobody has used it with a mouse on a real display yet.
  Not yet tried inside VMware Workstation (do the "first run" checklist in `RUNBOOK_MAVIA.md`).
* The real Member 3 inspector does not exist in the repository, so the M1 → M3 side was tested
  with `tests/m3_stub_inspector` (a test double written for this purpose, clearly named and not part of Module 3).
* Timing numbers in `graphs/` come from WSL1 where `fork` is slow (about 50 ms per `fork + exec` measured);
  run `make experiments` in the VM and commit the new CSV / PNG so the graph matches the machine used at the demo.
* The GUI "Corrupt a radar record" button of the specification belongs to M3's tab; M1 only offers the
  stand-in's `--corrupt` switch for demos.

## 6. Changes outside Module 1 (shared / admin files only)

`CMakeLists.txt` (builds `app/` + Module 1), `Makefile` (new), `README.md` (new), `.gitignore`,
`app/` (shared Qt main window), `xv6/`, `patches/`, `graphs/`, `report/`, `extra-feature/`, `tools/`.
`gui/main.cpp` and `gui/runwaytab.h` were removed (they were the old shared window and the old M1 tab; the
new ones live in `app/`). **Nothing under `m2_gates/`, `m3_weather/`, `gui/gatestab.h`, `gui/weathertab.h` was changed.**

## 7. Observations about the repository (not changed, for the group to decide)

* The specification asks for the folder names `module1-<RegID>/`, `module2-<RegID>/`, `module3-<RegID>/`
  and the repository name `CS325L-B-G18-<project>`. Module 1 now follows it; `m2_gates/` and `m3_weather/` do not
  (renaming them is a `git mv`, best done by their owners).
* Commit `bc048ff` ("Complete Member 2 (M1-M5 gates sync/timer, M6 SJF vs Priority+Aging, M7 Qt Gates tab)")
  was authored by Mavia and touches Member 2's area. The instructions say code a group-mate commits into
  your folder counts as theirs, and that history is read before the demo and can be asked about in the viva.
  From now on each member should commit only their own folder.
* All commits are between 2026-12-09 and 2026-12-19. The instructions ask for small commits from Week 9
  to Week 14; a late burst will be questioned. Do not rewrite history, do not back-date.
