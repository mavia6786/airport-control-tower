# Extra feature (group): Flight Control – Hold, Resume and Divert by process group

New mechanism: process groups (`setpgid`, `killpg`) with `SIGSTOP` / `SIGCONT`, and signal sets (`sigprocmask`).

| Part | Member | Where | State |
|---|---|---|---|
| Put all legtrack children of a flight in one process group (`setpgid`); `killpg` for SIGSTOP / SIGCONT / SIGTERM | 1 – Mavia | `module1-242809/radar_engine.c` (`spawn_sentinel`, `do_hold`, `do_resume`, `do_divert`) | done, tested (`tests/run_all.sh` T5, T9) |
| GUI buttons Hold / Resume / Divert per flight and "Hold all" (Queue tab); Holding / Diverted states; give a held flight's bandwidth share to the other active flights | 2 – Khubaib | `m2_gates/ops_manager.c` has the Hold / Resume / Divert states; the buttons and the bandwidth hand-over are Member 2's | see below |
| Block SIGINT / SIGUSR1 with `sigprocmask` during the final merge; on Divert delete the temp legs and the partial flight record | 3 – Anzar | not in the repository yet | open |

**How M2 reaches M1.** M1's engine accepts these lines on `/tmp/atc_flights` (the same FIFO that
carries the flights): `HOLD <id>`, `RESUME <id>`, `DIVERT <id>`, `HOLDALL`, `RESUMEALL`.
Member 2 only has to `write()` such a line when the button is pressed (or when `process_command`
in `ops_manager.c` handles the same words). M1's own tab has the same buttons for testing.

**Experiment** (Member 1 part): x = legs per flight (4-64), y = time to hold the whole flight (ms),
`killpg` vs `kill()` on each child: `module1-242809/pg_exp.c`, data `graphs/extra_pgroup_results.csv`,
picture `graphs/extra_pgroup_graph.png`. Result on the development machine: the signalling calls
cost about half as much with `killpg` (one system call instead of N), while the time until every
child is actually stopped is dominated by the kernel stopping the processes and is almost equal.

**Unseen test at the demo** – what to say: a flight is a process group; Hold stops all its
children with one `killpg(pgid, SIGSTOP)`; the dispatcher also stops launching new slices for a held
flight; Resume sends SIGCONT; Divert sends SIGTERM then SIGCONT (a stopped process only dies after it
is continued) and deletes the temp legs.
