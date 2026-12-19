
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>

#include "arrival_queue.h"

#define MAX_FLIGHTS 100
#define MAX_RUNWAY_SLOTS 3

#define FIFO_FLIGHTS "/tmp/atc_flights"
#define FIFO_CLEARED "/tmp/atc_cleared"

#define TOKEN_CAPACITY 20
#define TOKENS_PER_FLIGHT 2
#define TOKEN_REFILL_AMOUNT 1

typedef enum {
    WAITING,
    ACTIVE,
    HELD,
    COMPLETED,
    DIVERTED
} FlightState;

typedef struct {
    char id[20];
    int arrival_time;
    int service_time;
    int priority;
    int emergency;
    int admitted;
    int completed;
    int remaining_time;
    FlightState state;
} Flight;

static Flight flights[MAX_FLIGHTS];

static int flight_count = 0;
static int active_flights = 0;
static int current_time = 0;
static int radio_tokens = 0;

static volatile sig_atomic_t stop = 0;
static volatile sig_atomic_t timer_tick = 0;

static pthread_mutex_t queue_mutex =
    PTHREAD_MUTEX_INITIALIZER;

static sem_t runway_sem;

static int fifo_flights_fd = -1;
static int fifo_cleared_fd = -1;

/* Timer signal */
static void timer_handler(int sig)
{
    (void)sig;
    timer_tick = 1;
}

/* Stop signal */
static void stop_handler(int sig)
{
    (void)sig;
    stop = 1;
}

/* Flight schedule parser child */
static void parser_process(void)
{
    FILE *fp = fopen("flight_schedule.txt", "r");

    if (!fp) {
        perror("flight_schedule.txt");
        exit(1);
    }

    char line[128];

    while (fgets(line, sizeof(line), fp)) {
        if (line[0] == '#' || line[0] == '\n')
            continue;

        printf("%s", line);
    }

    fclose(fp);
    exit(0);
}

/* Load flight schedule through pipe and child process */
static int load_schedule(void)
{
    int pipefd[2];

    if (pipe(pipefd) == -1) {
        perror("pipe");
        return -1;
    }

    pid_t pid = fork();

    if (pid < 0) {
        perror("fork");
        close(pipefd[0]);
        close(pipefd[1]);
        return -1;
    }

    if (pid == 0) {
        dup2(pipefd[1], STDOUT_FILENO);
        close(pipefd[0]);
        close(pipefd[1]);

        execl("./ops_manager", "ops_manager",
              "--parser", (char *)NULL);

        perror("exec");
        _exit(1);
    }

    close(pipefd[1]);

    FILE *input = fdopen(pipefd[0], "r");

    if (!input) {
        perror("fdopen");
        close(pipefd[0]);
        waitpid(pid, NULL, 0);
        return -1;
    }

    char line[128];

    while (fgets(line, sizeof(line), input)) {
        Flight f = {0};

        if (line[0] == '#' || line[0] == '\n')
            continue;

        int result = sscanf(
            line, "%19s %d %d %d %d",
            f.id,
            &f.arrival_time,
            &f.service_time,
            &f.priority,
            &f.emergency
        );

        if (result != 5)
            continue;

        if (f.arrival_time < 0 ||
            f.service_time <= 0 ||
            f.priority < 1 ||
            f.priority > 3 ||
            (f.emergency != 0 && f.emergency != 1))
            continue;

        if (flight_count >= MAX_FLIGHTS)
            break;

        f.remaining_time = f.service_time;
        f.state = WAITING;

        flights[flight_count++] = f;
    }

    fclose(input);

    int status;
    waitpid(pid, &status, 0);

    printf("[M2] Loaded %d flights.\n", flight_count);

    return flight_count;
}

/* Radio bandwidth token refill */
static void refill_tokens(void)
{
    pthread_mutex_lock(&queue_mutex);

    radio_tokens += TOKEN_REFILL_AMOUNT;

    if (radio_tokens > TOKEN_CAPACITY)
        radio_tokens = TOKEN_CAPACITY;

    pthread_mutex_unlock(&queue_mutex);
}

/* Select flight using the separate Arrival Queue module */
static int select_flight(int use_priority)
{
    ArrivalQueue arrival_queue;
    int original_indices[MAX_FLIGHTS];

    init_queue(&arrival_queue);

    for (int i = 0; i < flight_count; i++) {

        if (flights[i].state != WAITING)
            continue;

        QueueFlight qf = {0};

        snprintf(qf.flight_id, sizeof(qf.flight_id),
                 "%s", flights[i].id);

        qf.arrival_time = flights[i].arrival_time;
        qf.service_time = flights[i].service_time;
        qf.priority = flights[i].priority;
        qf.emergency = flights[i].emergency;

        if (add_flight(&arrival_queue, qf)) {
            original_indices[arrival_queue.count - 1] = i;
        }
    }

    SchedulingPolicy policy =
        use_priority ? PRIORITY_AGING : SJF;

    int queue_index = select_next_flight(
        &arrival_queue,
        current_time,
        policy
    );

    if (queue_index == -1)
        return -1;

    int selected_flight = original_indices[queue_index];

    remove_flight(&arrival_queue, queue_index);

    return selected_flight;
}

/* Send flight information to M1 */
static void send_flight(int index)
{
    char message[128];

    snprintf(message, sizeof(message),
        "%s %d %d\n",
        flights[index].id,
        flights[index].service_time,
        TOKENS_PER_FLIGHT);

    if (write(fifo_flights_fd,
              message, strlen(message)) < 0) {
        perror("FIFO flight write");
    }
    else {
        printf("[M2] Flight %s sent to M1.\n",
               flights[index].id);
    }
}

/* Process clearance messages from M3 */
static void read_clearance(void)
{
    char buffer[512];

    ssize_t n = read(fifo_cleared_fd,
                     buffer, sizeof(buffer) - 1);

    if (n <= 0)
        return;

    buffer[n] = '\0';

    char *line = strtok(buffer, "\n");

    while (line != NULL) {

        char flight_id[20];
        char status[20];

        if (sscanf(line, "%19s %19s",
                   flight_id, status) == 2) {

            pthread_mutex_lock(&queue_mutex);

            for (int i = 0; i < flight_count; i++) {

                if (strcmp(flights[i].id, flight_id) == 0 &&
                    flights[i].state == ACTIVE) {

                    if (strcmp(status, "CLEARED") == 0 ||
                        strcmp(status, "REJECTED") == 0) {

                        flights[i].state = COMPLETED;
                        flights[i].completed = 1;
                        active_flights--;

                        sem_post(&runway_sem);

                        printf("[M2] %s: %s. Runway slot released.\n",
                               flight_id, status);
                    }

                    break;
                }
            }

            pthread_mutex_unlock(&queue_mutex);
        }

        line = strtok(NULL, "\n");
    }
}

/* Find flight by ID */
static int find_flight(const char *id)
{
    for (int i = 0; i < flight_count; i++) {
        if (strcmp(flights[i].id, id) == 0)
            return i;
    }

    return -1;
}

/* Hold a flight */
static void hold_flight(const char *id)
{
    pthread_mutex_lock(&queue_mutex);

    int i = find_flight(id);

    if (i >= 0 && flights[i].state == ACTIVE) {
        flights[i].state = HELD;
        active_flights--;
        sem_post(&runway_sem);

        printf("[M2] Flight %s placed on HOLD.\n", id);
    }
    else {
        printf("[M2] Flight cannot be held.\n");
    }

    pthread_mutex_unlock(&queue_mutex);
}

/* Resume a flight */
static void resume_flight(const char *id)
{
    pthread_mutex_lock(&queue_mutex);

    int i = find_flight(id);

    if (i >= 0 && flights[i].state == HELD) {
        flights[i].state = WAITING;
        flights[i].admitted = 0;

        printf("[M2] Flight %s returned to arrival queue.\n", id);
    }
    else {
        printf("[M2] Flight cannot be resumed.\n");
    }

    pthread_mutex_unlock(&queue_mutex);
}

/* Divert a flight */
static void divert_flight(const char *id)
{
    pthread_mutex_lock(&queue_mutex);

    int i = find_flight(id);

    if (i >= 0 &&
        (flights[i].state == ACTIVE ||
         flights[i].state == HELD ||
         flights[i].state == WAITING)) {

        if (flights[i].state == ACTIVE) {
            active_flights--;
            sem_post(&runway_sem);
        }

        flights[i].state = DIVERTED;
        flights[i].completed = 1;

        printf("[M2] Flight %s DIVERTED.\n", id);
    }
    else {
        printf("[M2] Flight cannot be diverted.\n");
    }

    pthread_mutex_unlock(&queue_mutex);
}

/* Command handler */
static void process_command(char *command)
{
    char action[20];
    char id[20];

    if (sscanf(command, "%19s %19s", action, id) != 2) {
        printf("Format: HOLD FL101 / RESUME FL101 / DIVERT FL101\n");
        return;
    }

    if (strcmp(action, "HOLD") == 0)
        hold_flight(id);

    else if (strcmp(action, "RESUME") == 0)
        resume_flight(id);

    else if (strcmp(action, "DIVERT") == 0)
        divert_flight(id);

    else
        printf("Unknown command.\n");
}

/* Timer thread */
static void *timer_thread(void *arg)
{
    (void)arg;

    while (!stop) {
        usleep(20000);

        if (timer_tick) {
            timer_tick = 0;
            refill_tokens();
        }
    }

    return NULL;
}

/* Queue manager */
static void run_queue_manager(int use_priority)
{
    char command[128];

    while (!stop) {

        read_clearance();

        while (active_flights < MAX_RUNWAY_SLOTS) {

            pthread_mutex_lock(&queue_mutex);

            int selected = select_flight(use_priority);

            if (selected == -1 ||
                radio_tokens < TOKENS_PER_FLIGHT) {

                pthread_mutex_unlock(&queue_mutex);
                break;
            }

            if (sem_trywait(&runway_sem) == -1) {
                pthread_mutex_unlock(&queue_mutex);
                break;
            }

            radio_tokens -= TOKENS_PER_FLIGHT;

            flights[selected].state = ACTIVE;
            flights[selected].admitted = 1;
            active_flights++;

            pthread_mutex_unlock(&queue_mutex);

            send_flight(selected);
        }

        printf("\n[M2] Command (HOLD/RESUME/DIVERT ID, or ENTER): ");

        if (fgets(command, sizeof(command), stdin) != NULL) {
            if (strcmp(command, "\n") != 0)
                process_command(command);
        }

        int unfinished = 0;

        pthread_mutex_lock(&queue_mutex);

        for (int i = 0; i < flight_count; i++) {
            if (flights[i].state == WAITING ||
                flights[i].state == ACTIVE ||
                flights[i].state == HELD) {
                unfinished++;
            }
        }

        pthread_mutex_unlock(&queue_mutex);

        if (unfinished == 0)
            break;

        current_time++;
    }
}

/* Main */
int main(int argc, char *argv[])
{
    if (argc > 1 &&
        strcmp(argv[1], "--parser") == 0) {
        parser_process();
    }

    printf("====================================\n");
    printf(" AIRPORT CONTROL TOWER - M2 MODULE\n");
    printf(" Arrival Queue and Radio Bandwidth\n");
    printf("====================================\n");

    if (load_schedule() <= 0) {
        printf("[M2] No valid flights loaded.\n");
        return 1;
    }

    sem_init(&runway_sem, 0, MAX_RUNWAY_SLOTS);

    struct sigaction sa = {0};
    sa.sa_handler = timer_handler;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGALRM, &sa, NULL);

    struct sigaction si = {0};
    si.sa_handler = stop_handler;
    sigemptyset(&si.sa_mask);
    sigaction(SIGINT, &si, NULL);

    struct itimerval timer = {0};

    timer.it_value.tv_usec = 100000;
    timer.it_interval.tv_usec = 100000;

    setitimer(ITIMER_REAL, &timer, NULL);

    if (mkfifo(FIFO_FLIGHTS, 0666) == -1 &&
        errno != EEXIST) {
        perror("mkfifo flights");
        return 1;
    }

    if (mkfifo(FIFO_CLEARED, 0666) == -1 &&
        errno != EEXIST) {
        perror("mkfifo cleared");
        return 1;
    }

    fifo_flights_fd = open(FIFO_FLIGHTS, O_RDWR);
    fifo_cleared_fd = open(
        FIFO_CLEARED, O_RDWR | O_NONBLOCK);

    if (fifo_flights_fd < 0 || fifo_cleared_fd < 0) {
        perror("FIFO open");
        return 1;
    }

    radio_tokens = TOKEN_CAPACITY;

    pthread_t timer_tid;

    pthread_create(&timer_tid, NULL, timer_thread, NULL);

    printf("\nSelect scheduling algorithm:\n");
    printf("1. Shortest Job First\n");
    printf("2. Priority + Aging\n");
    printf("Choice: ");

    int choice = 1;

    if (scanf("%d", &choice) != 1 ||
        (choice != 1 && choice != 2)) {
        choice = 1;
    }

    getchar();

    run_queue_manager(choice == 2);

    stop = 1;

    pthread_join(timer_tid, NULL);

    close(fifo_flights_fd);
    close(fifo_cleared_fd);

    sem_destroy(&runway_sem);
    pthread_mutex_destroy(&queue_mutex);

    printf("\n[M2] Resources cleaned up.\n");

    return 0;
}
