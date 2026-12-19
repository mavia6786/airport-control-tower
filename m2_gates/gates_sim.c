
#include <stdio.h>
#include <stdlib.h>

#define MAX_FLIGHTS 100

typedef struct {
    int id;
    int arrival_time;
    int service_time;
    int priority;
    int emergency;
} Flight;

double simulate_sjf(Flight flights[], int n) {
    int done[MAX_FLIGHTS] = {0};
    int completed = 0;
    int current_time = 0;
    double total_wait = 0;

    while (completed < n) {
        int best = -1;

        for (int i = 0; i < n; i++) {
            if (done[i] || flights[i].arrival_time > current_time)
                continue;

            if (best == -1 ||
                flights[i].service_time < flights[best].service_time) {
                best = i;
            }
        }

        if (best == -1) {
            current_time++;
            continue;
        }

        total_wait += current_time - flights[best].arrival_time;
        current_time += flights[best].service_time;

        done[best] = 1;
        completed++;
    }

    return total_wait / n;
}

double simulate_priority_aging(Flight flights[], int n) {
    int done[MAX_FLIGHTS] = {0};
    int completed = 0;
    int current_time = 0;
    double total_wait = 0;

    while (completed < n) {
        int best = -1;
        int best_priority = 999999;

        for (int i = 0; i < n; i++) {
            if (done[i] || flights[i].arrival_time > current_time)
                continue;

            int waiting = current_time - flights[i].arrival_time;

            int effective_priority =
                flights[i].priority - (waiting / 10);

            if (flights[i].emergency)
                effective_priority -= 1000;

            if (best == -1 ||
                effective_priority < best_priority) {
                best = i;
                best_priority = effective_priority;
            }
        }

        if (best == -1) {
            current_time++;
            continue;
        }

        total_wait += current_time - flights[best].arrival_time;
        current_time += flights[best].service_time;

        done[best] = 1;
        completed++;
    }

    return total_wait / n;
}

int main(void) {
    FILE *fp = fopen("m6_arrival_results.csv", "w");

    if (!fp) {
        perror("Cannot create results file");
        return 1;
    }

    fprintf(fp,
        "queued_flights,sjf_wait_seconds,prio_aging_wait_seconds\n");

    srand(99);

    for (int n = 5; n <= 50; n += 5) {
        Flight flights[MAX_FLIGHTS];

        for (int i = 0; i < n; i++) {
            flights[i].id = i + 1;
            flights[i].arrival_time = i * 2;
            flights[i].service_time = 4 + rand() % 12;
            flights[i].priority = 1 + rand() % 3;

            flights[i].emergency = (i % 10 == 0);
        }

        double sjf = simulate_sjf(flights, n);
        double priority =
            simulate_priority_aging(flights, n);

        fprintf(fp, "%d,%.2f,%.2f\n", n, sjf, priority);

        printf("Flights: %2d | SJF: %.2f sec | Priority+Aging: %.2f sec\n",
               n, sjf, priority);
    }

    fclose(fp);

    printf("\nM6 arrival scheduling experiment completed.\n");

    return 0;
}
