import csv
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

frames, fifo, lru = [], [], []
with open("buffer_results.csv") as f:
    for row in csv.DictReader(f):
        frames.append(int(row["frames"]))
        fifo.append(int(row["fifo_faults"]))
        lru.append(int(row["lru_faults"]))

plt.figure(figsize=(7, 4.5))
plt.plot(frames, fifo, marker="o", label="FIFO")
plt.plot(frames, lru, marker="s", label="LRU")
plt.xlabel("Buffer frames")
plt.ylabel("Page faults during the merge")
plt.title("M3: FIFO vs LRU merge buffer pool")
plt.grid(True, alpha=0.3)
plt.legend()
plt.tight_layout()
plt.savefig("buffer_graph.png", dpi=150)
print("saved buffer_graph.png")
