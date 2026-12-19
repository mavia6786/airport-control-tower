#!/usr/bin/env python3
"""M6 graph for Module 1: FCFS vs Round Robin (legs per flight -> leg waiting time).
Reads ../graphs/m6_m1_results.csv (written by ./sched_sim) and writes ../graphs/m6_m1_graph.png."""
import csv
import os
import sys

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

here = os.path.dirname(os.path.abspath(__file__))
src = os.path.join(here, "..", "..", "graphs", "m6_m1_results.csv")
dst = os.path.join(here, "..", "..", "graphs", "m6_m1_graph.png")
if not os.path.exists(src):
    sys.exit("run ./sched_sim first (it writes " + src + ")")

rows = list(csv.DictReader(open(src)))
x = [int(r["legs"]) for r in rows]
fw = [float(r["fcfs_wait_ms"]) for r in rows]
rw = [float(r["rr_wait_ms"]) for r in rows]
ff = [float(r["fcfs_first_ms"]) for r in rows]
rf = [float(r["rr_first_ms"]) for r in rows]

fig, (a, b) = plt.subplots(1, 2, figsize=(11, 4.2))
a.plot(x, fw, "o-", color="#1f77b4", label="FCFS")
a.plot(x, rw, "s--", color="#d62728", label="Round Robin (4 KB quantum)")
a.set_xlabel("legs per flight")
a.set_ylabel("average leg waiting time (ms)")
a.set_title("M1: waiting time (finish - own copy time)")
a.grid(alpha=0.3)
a.legend()

b.plot(x, ff, "o-", color="#1f77b4", label="FCFS")
b.plot(x, rf, "s--", color="#d62728", label="Round Robin (4 KB quantum)")
b.set_xlabel("legs per flight")
b.set_ylabel("average time until a leg first runs (ms)")
b.set_title("M1: response time")
b.grid(alpha=0.3)
b.legend()

fig.suptitle("Dispatching legs on 4 radar tracks: FCFS vs Round Robin", fontsize=11)
fig.tight_layout()
fig.savefig(dst, dpi=140)
print("saved", os.path.normpath(dst))
