
#ifndef ARRIVAL_QUEUE_H
#define ARRIVAL_QUEUE_H

#define MAX_FLIGHTS 100
#define AGING_INTERVAL 10

typedef struct {
    char flight_id[16];
    int arrival_time;
    int service_time;
    int priority;
    int emergency;
} Flight;

typedef struct {
    Flight flights[MAX_FLIGHTS];
    int count;
} ArrivalQueue;

typedef enum {
    SJF,
    PRIORITY_AGING
} SchedulingPolicy;

void init_queue(ArrivalQueue *queue);

int add_flight(ArrivalQueue *queue, Flight flight);

int select_next_flight(
    ArrivalQueue *queue,
    int current_time,
    SchedulingPolicy policy
);

int remove_flight(ArrivalQueue *queue, int index);

void display_queue(ArrivalQueue *queue);

#endif
