# Airport Control Tower – Group 18 (Project B5)

A control-tower simulator for one Linux machine. Controllers queue flights in a Qt window; each
flight's route is split into **legs** that are tracked in parallel from a mock radar feed, checked
with SHA-256 and merged into the final flight record that clears the flight.

| Member | Reg. No. | Module |
|---|---|---|
| Mavia Chaudhary | 242809 | **M1 – Radar Tracking Engine** (`module1-242809/`, tab "Radar Legs") |
| Muhammad Khubaib | 242806 | M2 – Arrival Queue & Radio Bandwidth (`m2_gates/`) |
| Anzar Shah | 242824 | M3 – Inspector & Clearance (`m3_weather/`) |

```
README.md           this file (build + run for the whole app)
Makefile            top level: make, make test, make run, make experiments
CMakeLists.txt      builds the shared Qt window (build/atc_gui) and Module 1
app/                shared Qt main window (main.cpp), the M1 tab (radartab.h ...), atc_gui.pro
gui/                the M2 / M3 tab widgets (gatestab.h, weathertab.h)
module1-242809/     Member 1 only: radar_engine, legtrack, tests, experiments
m2_gates/           Member 2 only
m3_weather/         Member 3 only
extra-feature/      group extra feature: Hold / Resume / Divert by process group
xv6/                shared xv6 source tree (xv6-public)
patches/            member1.patch, combined.patch (member2 / member3 add theirs)
graphs/             experiment data (.csv) and graph images (.png)
report/             final report (PDF + sources), audit of M1 against the specification
tools/              helper scripts (integration run, commit helper)
```

## 1. What you need (Ubuntu 22.04 or 24.04, also fine in a VMware Workstation VM)

```bash
sudo apt update
sudo apt install -y build-essential cmake git qtbase5-dev python3-matplotlib qemu-system-x86
```

## 2. Build

```bash
git clone https://github.com/mavia6786/airport-control-tower.git
cd airport-control-tower
make            # M1 + M2 + M3 programs and the Qt window  ->  build/atc_gui
```

Only Module 1: `make m1`. Qt window only: `make gui`.

## 3. Run the application

```bash
make run        # or: ./build/atc_gui
```

The window has one tab per module. In **Radar Legs (M1)**:

1. press **Start** – the radar engine starts as a child process (`module1-242809/radar_engine`);
2. press **8-leg test** (or **Track flight**) – eight `legtrack` children start, the radar scope,
   route map and one progress card per leg show what is happening;
3. try **Hold / Resume / Divert**, **Round Robin** + Apply, **kill -9 a running leg** (the leg is
   re-queued and the flight still completes), **Stop (Ctrl+C)** (clean shutdown).

Ctrl+C in the terminal that started the window closes everything cleanly as well (no zombies,
FIFOs removed, partial files deleted).

### Integrated run with the other modules

M2 writes admitted flights to `/tmp/atc_flights`; M1 reads them, tracks the legs and writes every
finished leg to `/tmp/atc_legdone` for M3. M3 answers on `/tmp/atc_retry` (bad leg) and, once the
record is merged, on `/tmp/atc_cleared` (frees the runway slot in M2).

* Start M1 first (GUI **Start**, or `cd module1-242809 && ./radar_engine`), then M2
  (`cd m2_gates && ./ops_manager`, or the Gates tab).
* `tools/integration_m2_m1.sh` runs the real, unmodified `ops_manager` against M1 and a **test
  double of M3** (`module1-242809/tests/m3_stub_inspector`, see "Status" below) and prints the whole
  chain: 5 flights, never more than 3 active, every merged record equal to the original feed.

## 4. Tests and experiments

```bash
make test          # Module 1: 9 test cases, 39 checks (8 legs, kill -9, flipped byte, Ctrl+C, hold ...)
make experiments   # re-run sched_sim and pg_exp, redraw graphs/*.png  (takes ~4 minutes)
```

Graphs: `graphs/m6_m1_graph.png` (FCFS vs Round Robin, x = legs per flight 2-32, y = average leg
waiting time) and `graphs/extra_pgroup_graph.png` (killpg vs one signal per child, x = legs 4-64,
y = time to hold the flight).

## 5. xv6

```bash
cd xv6
make qemu CPUS=1       # boots in QEMU; at the xv6 prompt type:  prio_test
```

`prio_test` forks three busy children with levels 2 / 5 / 9 and prints the finish order
(high, medium, low). Each member's own xv6 change is in `patches/memberN.patch`;
`patches/combined.patch` applies to a clean xv6 from the top folder (`git apply patches/combined.patch`).

## 6. Interfaces (FIFOs, all under /tmp)

| FIFO | From → To | One line |
|---|---|---|
| `atc_flights` | M2 → M1 | `id service_time tokens` (M2 build) or `id callsign legs priority bandwidthKBps`; also `HOLD id`, `RESUME id`, `DIVERT id` |
| `atc_legdone` | M1 → M3 | `id leg tempfile sha256 nlegs` (the first four fields are the specification, `nlegs` is appended) |
| `atc_retry` | M3 → M1 | `id leg` (re-track this leg) |
| `atc_cleared` | M3 → M2 | `id CLEARED` or `id REJECTED` |

## 7. Status per module (honest summary, see `report/` for details)

* **M1** – complete and tested; see `report/M1_audit.md`.
* **M2** – `ops_manager` runs against M1 as described above. Its Hold / Resume / Divert only change
  M2's own state; to stop the legtrack processes it has to write `HOLD id` / `RESUME id` / `DIVERT id`
  to `/tmp/atc_flights` (M1 already understands these lines).
* **M3** – the code in `m3_weather/` is a weather / slot manager. The inspector and merger of the
  specification (`sha256sum` child, `atc_legdone` reader, merge buffer pool FIFO vs LRU, `atc_retry`,
  `atc_cleared`) are not in the repository yet. Until then M1 is tested against the stand-in
  `module1-242809/tests/m3_stub_inspector`, a test double written only for M1's tests and demo.
