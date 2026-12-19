
import csv
import matplotlib.pyplot as plt

flights = []
sjf = []
priority = []

with open("m6_arrival_results.csv", "r") as file:
    reader = csv.DictReader(file)

    for row in reader:
        flights.append(int(row["queued_flights"]))
        sjf.append(float(row["sjf_wait_seconds"]))
        priority.append(float(row["prio_aging_wait_seconds"]))

plt.figure(figsize=(9, 5))

plt.plot(
    flights, sjf,
    marker="o",
    label="Shortest Job First"
)

plt.plot(
    flights, priority,
    marker="s",
    label="Priority with Aging"
)

plt.xlabel("Number of Queued Flights")
plt.ylabel("Average Flight Waiting Time (seconds)")
plt.title("M6: Arrival Scheduling Algorithm Comparison")

plt.legend()
plt.grid(True)
plt.tight_layout()

plt.savefig("m6_arrival_graph.png", dpi=300)

print("M6 graph saved successfully.")
