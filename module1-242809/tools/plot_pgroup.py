#!/usr/bin/env python3
"""Extra feature graph (Member 1 part): time to hold a whole flight, killpg vs one by one.
Reads ../graphs/extra_pgroup_results.csv (written by ./pg_exp), writes ../graphs/extra_pgroup_graph.png."""
import csv
import os
import sys

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

here = os.path.dirname(os.path.abspath(__file__))
src = os.path.join(here, "..", "..", "graphs", "extra_pgroup_results.csv")
dst = os.path.join(here, "..", "..", "graphs", "extra_pgroup_graph.png")
if not os.path.exists(src):
    sys.exit("run ./pg_exp first (it writes " + src + ")")

rows = list(csv.DictReader(open(src)))
x = [int(r["legs"]) for r in rows]
held_g = [float(r["killpg_ms"]) for r in rows]
held_o = [float(r["one_by_one_ms"]) for r in rows]
send_g = [float(r["killpg_send_ms"]) for r in rows]
send_o = [float(r["one_by_one_send_ms"]) for r in rows]

fig, (a, b) = plt.subplots(1, 2, figsize=(11, 4.2))
a.plot(x, held_g, "o-", color="#2ca02c", label="killpg(SIGSTOP)")
a.plot(x, held_o, "s--", color="#ff7f0e", label="kill() on each child")
a.set_xlabel("legs (children) per flight")
a.set_ylabel("time until whole flight is held (ms)")
a.set_title("until every child is seen stopped")
a.grid(alpha=0.3)
a.legend()

b.plot(x, send_g, "o-", color="#2ca02c", label="killpg(SIGSTOP)")
b.plot(x, send_o, "s--", color="#ff7f0e", label="kill() on each child")
b.set_xlabel("legs (children) per flight")
b.set_ylabel("time spent in the signalling calls (ms)")
b.set_title("signalling cost only")
b.grid(alpha=0.3)
b.legend()

fig.suptitle("Hold a flight: process group vs one signal per child", fontsize=11)
fig.tight_layout()
fig.savefig(dst, dpi=140)
print("saved", os.path.normpath(dst))
