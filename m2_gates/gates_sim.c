#include <stdio.h>
#include <stdlib.h>

typedef struct {
    int id;
    int arrival;
    int burst;     /* gate turnaround time (min) */
    int priority;  /* chhota number = zyada priority (1=High, 2=Med, 3=Low) */
} GateJob;

static double avg_wait_sjf(GateJob *j, int n) {
    int done[100] = {0};
    int completed = 0, time = 0;
    double total_wait = 0;

    while (completed < n) {
        int best = -1;
        for (int i = 0; i < n; i++) {
            if (!done[i] && j[i].arrival <= time) {
                if (best == -1 || j[i].burst < j[best].burst ||
                    (j[i].burst == j[best].burst && j[i].arrival < j[best].arrival)) {
                    best = i;
                }
            }
        }
        if (best == -1) { time++; continue; }
        total_wait += (time - j[best].arrival);
        time += j[best].burst;
        done[best] = 1;
        completed++;
    }
    return total_wait / n;
}

static double avg_wait_prio_aging(GateJob *j, int n) {
    int done[100] = {0};
    int completed = 0, time = 0;
    double total_wait = 0;

    while (completed < n) {
        int best = -1;
        int best_eff = 999999;
        for (int i = 0; i < n; i++) {
            if (!done[i] && j[i].arrival <= time) {
                int wait = time - j[i].arrival;
                /* Aging: har 10 min wait par effective priority 1 level improve hoti hai */
                int eff_prio = j[i].priority - (wait / 10);
                if (best == -1 || eff_prio < best_eff ||
                    (eff_prio == best_eff && j[i].arrival < j[best].arrival)) {
                    best = i;
                    best_eff = eff_prio;
                }
            }
        }
        if (best == -1) { time++; continue; }
        total_wait += (time - j[best].arrival);
        time += j[best].burst;
        done[best] = 1;
        completed++;
    }
    return total_wait / n;
}

int main(void) {
    FILE *fp = fopen("m6_gates_results.csv", "w");
    if (!fp) { perror("fopen"); return 1; }
    fprintf(fp, "jobs,sjf_wait_min,prio_aging_wait_min\n");

    srand(99);
    for (int n = 5; n <= 50; n += 5) {
        GateJob j[100];
        for (int i = 0; i < n; i++) {
            j[i].id = i + 1;
            j[i].arrival = i * 2;
            j[i].burst = 4 + (rand() % 12);
            j[i].priority = 1 + (rand() % 3);
        }
        double sjf = avg_wait_sjf(j, n);
        double pa  = avg_wait_prio_aging(j, n);
        fprintf(fp, "%d,%.2f,%.2f\n", n, sjf, pa);
        printf("Jobs=%2d | SJF=%.2f min | Priority+Aging=%.2f min\n", n, sjf, pa);
    }

    fclose(fp);
    printf("Saved results to m6_gates_results.csv\n");
    return 0;
}
