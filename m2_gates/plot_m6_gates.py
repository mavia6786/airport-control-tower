import csv
import matplotlib.pyplot as plt

jobs, sjf, pa = [], [], []
with open("m6_gates_results.csv", "r") as f:
    reader = csv.DictReader(f)
    for row in reader:
        jobs.append(int(row["jobs"]))
        sjf.append(float(row["sjf_wait_min"]))
        pa.append(float(row["prio_aging_wait_min"]))

plt.figure(figsize=(8, 5))
plt.plot(jobs, sjf, marker='o', label='SJF (Shortest Job First)')
plt.plot(jobs, pa, marker='s', label='Priority + Aging')
plt.xlabel("Number of Gate Turnaround Jobs")
plt.ylabel("Average Waiting Time (min)")
plt.title("M6 (Gates): SJF vs Priority + Aging")
plt.legend()
plt.grid(True)
plt.tight_layout()
plt.savefig("m6_gates_graph.png")
print("Graph saved as m6_gates_graph.png")
