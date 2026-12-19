
#ifndef ARRIVAL_QUEUE_H
#define ARRIVAL_QUEUE_H

#define QUEUE_MAX_FLIGHTS 100
#define QUEUE_AGING_INTERVAL 10

typedef struct {
    char flight_id[20];
    int arrival_time;
    int service_time;
    int priority;
    int emergency;
} QueueFlight;

typedef struct {
    QueueFlight flights[QUEUE_MAX_FLIGHTS];
    int count;
} ArrivalQueue;

typedef enum {
    SJF,
    PRIORITY_AGING
} SchedulingPolicy;

void init_queue(ArrivalQueue *queue);

int add_flight(ArrivalQueue *queue, QueueFlight flight);

int select_next_flight(
    ArrivalQueue *queue,
    int current_time,
    SchedulingPolicy policy
);

int remove_flight(ArrivalQueue *queue, int index);

void display_queue(ArrivalQueue *queue);

#endif
