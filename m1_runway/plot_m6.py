import csv
import matplotlib.pyplot as plt

flights, fcfs, prio = [], [], []
with open("m6_results.csv", "r") as f:
    reader = csv.DictReader(f)
    for row in reader:
        flights.append(int(row["flights"]))
        fcfs.append(float(row["fcfs_wait_ms"]))
        prio.append(float(row["priority_wait_ms"]))

plt.figure(figsize=(8, 5))
plt.plot(flights, fcfs, marker='o', label='FCFS')
plt.plot(flights, prio, marker='s', label='Priority Scheduling')
plt.xlabel("Number of Flights")
plt.ylabel("Average Waiting Time (ms)")
plt.title("M6: FCFS vs Priority Runway Scheduling")
plt.legend()
plt.grid(True)
plt.tight_layout()
plt.savefig("m6_graph.png")
print("Graph saved as m6_graph.png")
