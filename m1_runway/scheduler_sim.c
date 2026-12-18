#include <stdio.h>
#include <stdlib.h>

typedef struct {
    int id;
    int arrival;
    int burst;     /* runway time (ms) */
    int priority;  /* chhota number = zyada priority (1=Emergency, 2=Arrival, 3=Departure) */
} Flight;

static double avg_wait_fcfs(Flight *f, int n) {
    int time = 0;
    double total_wait = 0;
    for (int i = 0; i < n; i++) {
        if (time < f[i].arrival) time = f[i].arrival;
        total_wait += (time - f[i].arrival);
        time += f[i].burst;
    }
    return total_wait / n;
}

static double avg_wait_priority(Flight *f, int n) {
    int done[100] = {0};
    int completed = 0, time = 0;
    double total_wait = 0;

    while (completed < n) {
        int best = -1;
        for (int i = 0; i < n; i++) {
            if (!done[i] && f[i].arrival <= time) {
                if (best == -1 || f[i].priority < f[best].priority ||
                    (f[i].priority == f[best].priority && f[i].arrival < f[best].arrival)) {
                    best = i;
                }
            }
        }
        if (best == -1) {
            time++;
            continue;
        }
        total_wait += (time - f[best].arrival);
        time += f[best].burst;
        done[best] = 1;
        completed++;
    }
    return total_wait / n;
}

int main(void) {
    FILE *fp = fopen("m6_results.csv", "w");
    if (!fp) {
        perror("fopen");
        return 1;
    }
    fprintf(fp, "flights,fcfs_wait_ms,priority_wait_ms\n");

    srand(42);
    for (int n = 5; n <= 50; n += 5) {
        Flight f[100];
        for (int i = 0; i < n; i++) {
            f[i].id = i + 1;
            f[i].arrival = i * 2;
            f[i].burst = 5 + (rand() % 10);
            f[i].priority = 1 + (rand() % 3);
        }
        double fcfs = avg_wait_fcfs(f, n);
        double prio = avg_wait_priority(f, n);
        fprintf(fp, "%d,%.2f,%.2f\n", n, fcfs, prio);
        printf("Flights=%2d | FCFS=%.2f ms | Priority=%.2f ms\n", n, fcfs, prio);
    }

    fclose(fp);
    printf("Saved results to m6_results.csv\n");
    return 0;
}
