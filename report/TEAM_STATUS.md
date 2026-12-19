# Who does what (from the proposal) and where the repository stands

Source: *Project Specification Document B5, section 3 and 4* and *Semester Project Instructions*.
Status for M2 and M3 comes from **reading the files in the repository** (nothing there was changed or run
beyond compiling `ops_manager.c` and using it in an integration test). The owners should check each line.

## 1. Division of work in the proposal

| Item | Member 1 – Mavia (242809) | Member 2 – Khubaib (242806) | Member 3 – Anzar (242824) |
|---|---|---|---|
| Module | M1 Radar Tracking Engine | M2 Arrival Queue & Radio Bandwidth | M3 Inspector & Clearance |
| Child process (fork+exec) | `legtrack` per leg | `flightparse` reads the schedule | `sha256sum` per leg |
| IPC | pipe legtrack→engine; FIFO `atc_legdone` out | pipe flightparse→queue; FIFO `atc_flights` out | pipe sha256sum→inspector; FIFO `atc_retry` out |
| Signals | SIGCHLD reaper, SIGINT | SIGALRM (setitimer 100 ms) token bucket, SIGINT | SIGUSR1 = "Inspect now", SIGINT |
| Threads | dispatcher, progress-reader, per-leg watchers (detached) | admission, GUI-command, bandwidth (custom stack size) | 2 inspector workers, merger (detached) |
| Sync | semaphore 4 radar tracks, mutex leg table | semaphore 3 runway slots, mutex queue + token bucket | semaphore verified legs, mutex merge buffer pool |
| M6 algorithm / graph | FCFS vs Round Robin; legs 2-32 vs avg leg wait | SJF vs Priority+aging; flights 5-50 vs avg flight wait | FIFO vs LRU page replacement; frames 2-16 vs page faults |
| GUI tab | Radar Legs | Arrival Queue | Inspect & Clear |
| xv6 | `setpriority(pid, level)` + `prio_test` | `setquota(ticks)` + `quota_test` | `getexittime(pid)` + `exit_test` |
| Extra feature part | process groups, `killpg` | Hold / Resume / Divert buttons and states, bandwidth hand-over | `sigprocmask` during final merge, delete temp legs on Divert |
| Own test cases | 8 legs / no zombies; `kill -9` a leg | queue order SJF vs Priority, max 3 active; kill M1 → EPIPE, no crash | merge 4 legs = original hash; flip a byte → retry |

## 2. Member 1 – Mavia: done (this work)

Everything in the Member 1 column above is implemented and tested, see `M1_audit.md`.
Two things stay with Mavia before submission: run the "first run" checklist in the VM, and commit /
push in small steps from her own account (`tools/commit_m1.sh`).

## 3. Member 2 – Khubaib: what the repository shows

| Item | State |
|---|---|
| Queue: SJF vs Priority + aging, emergency first, 3 runway slots, token bucket (`ops_manager.c`) | present, works against M1 |
| `flightparse` child (fork + exec + pipe + waitpid) | present (the program execs itself with `--parser`) |
| FIFOs `atc_flights` (write), `atc_cleared` (read, frees the slot) | present; verified with M1 |
| SIGALRM every 100 ms | present (handler only sets a flag, the refill is done in `timer_thread`) |
| SIGINT clean exit | stops the loop; **the two FIFOs are not `unlink`ed** (spec: each module removes the FIFOs it created) |
| Threads | one extra thread (timer). Spec: admission thread, GUI-command thread, bandwidth thread **with custom stack size** (`pthread_attr_setstacksize`) – not there |
| Test "kill the Radar Engine → queue gets EPIPE, keeps flights waiting" | `atc_flights` is opened `O_RDWR`, so the write never fails with EPIPE; open it write-only (non-blocking) and handle EPIPE / SIGPIPE |
| M6 SJF vs Priority + aging, graph | `gates_sim.c`, CSV and PNG present |
| GUI "Queue" tab: flight table (state, size, priority), Add / Remove, bandwidth slider, bandwidth gauge | the tab in `gui/gatestab.h` is a gates / ground-crew view (3 job rows), not this |
| xv6 `setquota(int ticks)` + `quota_test` | no xv6 tree in the repository yet |
| Extra: Hold / Resume / Divert | states exist in `ops_manager.c`; the GUI buttons, "Hold all", bandwidth hand-over are missing; to stop M1's children write `HOLD id` / `RESUME id` / `DIVERT id` to `/tmp/atc_flights` |
| Files `m2_gates/arrival_queue.c.` and `arrival_queue.h.` | names end with a dot: they cannot be checked out on Windows and are not compiled by anything; rename |

## 4. Member 3 – Anzar: what the repository shows

`m3_weather/` is a **weather manager and slot allocator** (`weather_mgr.c`, `wxgen.c`, First-Fit vs
Best-Fit). The module in the specification is the **Inspector & Clearance**; none of these exist yet:

| Item | State |
|---|---|
| `sha256sum` child, pipe, waitpid per finished leg | missing (`wxgen` plays that role for weather) |
| Reader of `atc_legdone`, writer of `atc_retry`, writer of `atc_cleared` | missing; M2's slots can never be freed without it |
| SIGUSR1 "Inspect now" | the handler there changes the weather |
| Threads: 2 inspector workers + detached merger; semaphore verified legs; mutex merge buffer pool | similar shape exists (2 allocator workers + detached logger), different purpose |
| M6 FIFO vs LRU page replacement for the merge buffer pool; graph frames 2-16 vs page faults | missing (First-Fit vs Best-Fit is there) |
| GUI "Inspect & Clear" tab (leg OK / Bad list, merge progress bar, final hash, Inspect now, Corrupt a radar record) | `gui/weathertab.h` is a one-line label |
| xv6 `getexittime(pid)` + `exit_test` | no xv6 tree yet |
| Extra: `sigprocmask` block during final merge, delete temp legs on Divert | missing |
| Test cases: merge 4 good legs; flip one byte → retry | missing |

Option the group may consider (their decision, M3 files were not touched): keep M3's weather work as a
bonus, but add the Inspector & Clearance module above, because the instructor marks "every requirement in
the brief (M1–M7, xv6, integration, extra feature)". For the interface M1 is ready now: read
`/tmp/atc_legdone` lines `id leg tempfile sha256 nlegs`, hash the file (`sha256sum` child), on a mismatch write
`id leg` to `/tmp/atc_retry`, after the merge write `id CLEARED` (or `REJECTED`) to `/tmp/atc_cleared`.
`module1-242809/tests/m3_stub_inspector.c` is a 190-line example of exactly that (a test double, not a
replacement for Member 3's own work).

## 5. Shared items (group)

| Item | State |
|---|---|
| Repository name `CS325L-B-G18-AirportControlTower`, all members collaborators | the repo is `mavia6786/airport-control-tower` – rename in Settings if the instructor requires the pattern |
| `README.md` with build and run steps | added |
| `CMakeLists.txt` / `Makefile`, `app/` with the shared Qt window and a `.pro` file | added |
| Folder names `module1-<RegID>` / `module2-<RegID>` / `module3-<RegID>` | Module 1 done; M2 and M3 to `git mv` their folders |
| `xv6/` shared tree, `patches/member1.patch`, `member2.patch`, `member3.patch`, `combined.patch` | xv6 tree and member1 added; the others must add their syscall (use numbers 23 and 24; M1 uses 22) |
| `graphs/` | M1's two graphs added; M2 / M3 keep theirs in their folders or move them here |
| `report/` final report PDF with system design, one chapter per module, integration, extra feature, each member's contribution | draft written (`final_report.pdf`); chapters 3 and 4 were written from the code and must be corrected by Khubaib and Anzar |
| Tag `final-submission`, `.zip` with `.git`, four items on Classroom | see `RUNBOOK_MAVIA.md`, section "Submission" |
| Demo: 3 flights × 6 legs, all tabs update; Ctrl+C: no zombies, FIFOs removed | M1 side tested; M2 and M3 tabs depend on their owners |
