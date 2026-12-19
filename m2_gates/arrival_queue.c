
#include <stdio.h>
#include "arrival_queue.h"

void init_queue(ArrivalQueue *queue) {
    queue->count = 0;
}

int add_flight(ArrivalQueue *queue, Flight flight) {
    if (queue->count >= MAX_FLIGHTS) {
        printf("Arrival queue is full!\n");
        return 0;
    }

    queue->flights[queue->count] = flight;
    queue->count++;

    printf("Flight %s added to arrival queue.\n",
           flight.flight_id);

    return 1;
}

int select_next_flight(
    ArrivalQueue *queue,
    int current_time,
    SchedulingPolicy policy
) {
    int best = -1;
    int best_priority = 999999;

    for (int i = 0; i < queue->count; i++) {
        Flight *f = &queue->flights[i];

        if (f->arrival_time > current_time) {
            continue;
        }

        if (policy == SJF) {
            if (best == -1 ||
                f->service_time <
                queue->flights[best].service_time ||
                (f->service_time ==
                 queue->flights[best].service_time &&
                 f->arrival_time <
                 queue->flights[best].arrival_time)) {
                best = i;
            }
        }
        else if (policy == PRIORITY_AGING) {
            int waiting_time =
                current_time - f->arrival_time;

            int effective_priority =
                f->priority -
                (waiting_time / AGING_INTERVAL);

            if (f->emergency) {
                effective_priority = -100000;
            }

            if (best == -1 ||
                effective_priority < best_priority ||
                (effective_priority == best_priority &&
                 f->arrival_time <
                 queue->flights[best].arrival_time)) {
                best = i;
                best_priority = effective_priority;
            }
        }
    }

    return best;
}

int remove_flight(ArrivalQueue *queue, int index) {
    if (index < 0 || index >= queue->count) {
        return 0;
    }

    printf("Flight %s removed from queue.\n",
           queue->flights[index].flight_id);

    for (int i = index; i < queue->count - 1; i++) {
        queue->flights[i] = queue->flights[i + 1];
    }

    queue->count--;

    return 1;
}

void display_queue(ArrivalQueue *queue) {
    printf("\n===== AIRPORT ARRIVAL QUEUE =====\n");

    if (queue->count == 0) {
        printf("No flights waiting.\n");
        return;
    }

    printf("Flight\tArrival\tService\tPriority\tEmergency\n");

    for (int i = 0; i < queue->count; i++) {
        Flight *f = &queue->flights[i];

        printf("%s\t%d\t%d\t%d\t\t%s\n",
               f->flight_id,
               f->arrival_time,
               f->service_time,
               f->priority,
               f->emergency ? "YES" : "NO");
    }
}
