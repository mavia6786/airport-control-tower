
import csv

import matplotlib

matplotlib.use("Agg")

import matplotlib.pyplot as plt



rows = list(csv.DictReader(open("results.csv")))

x = [int(r["requests"]) for r in rows]

plt.plot(x, [float(r["ff_wasted"]) for r in rows], marker="o", label="First-Fit")

plt.plot(x, [float(r["bf_wasted"]) for r in rows], marker="s", label="Best-Fit")

plt.xlabel("Number of slot requests")

plt.ylabel("Wasted minutes (fragmentation)")

plt.title("First-Fit vs Best-Fit slot allocation")

plt.legend()

plt.grid(True)

plt.savefig("slot_graph.png", dpi=150)

