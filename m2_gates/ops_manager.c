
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

#define MAX_FLIGHTS 100
#define MAX_RUNWAY_SLOTS 3

#define FIFO_FLIGHTS "/tmp/atc_flights"
#define FIFO_CLEARED "/tmp/atc_cleared"

#define TOKEN_CAPACITY 10
#define TOKENS_PER_FLIGHT 2

typedef struct {
    char id[20];
    int arrival_time;
    int service_time;
    int priority;
    int emergency;
    int completed;
    int admitted;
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

static int pipefd[2];
static int fifo_flights_fd = -1;
static int fifo_cleared_fd = -1;

/* Timer signal handler */
static void timer_handler(int sig)
{
    (void)sig;
    timer_tick = 1;
}

/* Stop signal handler */
static void stop_handler(int sig)
{
    (void)sig;
    stop = 1;
}

/* Read flight schedule in child process */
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

/* Load flights using fork and exec */
static int load_schedule(void)
{
    if (pipe(pipefd) == -1) {
        perror("pipe");
        return -1;
    }

    pid_t pid = fork();

    if (pid < 0) {
        perror("fork");
        return -1;
    }

    if (pid == 0) {
        dup2(pipefd[1], STDOUT_FILENO);

        close(pipefd[0]);
        close(pipefd[1]);

        execl("./ops_manager", "ops_manager",
              "--parser", (char *)NULL);

        perror("exec");
        exit(1);
    }

    close(pipefd[1]);

    FILE *input = fdopen(pipefd[0], "r");

    if (!input) {
        perror("fdopen");
        return -1;
    }

    char line[128];

    while (fgets(line, sizeof(line), input)) {
        if (line[0] == '#' || line[0] == '\n')
            continue;

        Flight f = {0};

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

        if (flight_count >= MAX_FLIGHTS)
            break;

        if (f.arrival_time < 0 ||
            f.service_time <= 0 ||
            f.priority < 1 ||
            f.priority > 3 ||
            (f.emergency != 0 && f.emergency != 1))
            continue;

        flights[flight_count++] = f;
    }

    fclose(input);

    int status;
    waitpid(pid, &status, 0);

    printf("[M2] Loaded %d flights.\n", flight_count);

    return flight_count;
}

/* Refill radio bandwidth tokens */
static void refill_tokens(void)
{
    pthread_mutex_lock(&queue_mutex);

    if (radio_tokens < TOKEN_CAPACITY)
        radio_tokens++;

    pthread_mutex_unlock(&queue_mutex);
}

/* SJF and Priority + Aging selection */
static int select_flight(int use_priority)
{
    int best = -1;
    int best_value = 999999;

    for (int i = 0; i < flight_count; i++) {

        if (flights[i].completed ||
            flights[i].admitted ||
            flights[i].arrival_time > current_time)
            continue;

        int value;

        if (flights[i].emergency) {
            value = -1000;
        }
        else if (use_priority) {
            int waiting =
                current_time - flights[i].arrival_time;

            value = flights[i].priority - (waiting / 10);
        }
        else {
            value = flights[i].service_time;
        }

        if (best == -1 ||
            value < best_value ||
            (value == best_value &&
             flights[i].arrival_time <
             flights[best].arrival_time)) {

            best = i;
            best_value = value;
        }
    }

    return best;
}

/* Send admitted flight to M1 */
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
        printf("[M2] Flight %s admitted and sent to M1.\n",
               flights[index].id);
    }
}

/* Read clearance messages from M3 */
static void read_clearance(void)
{
    char buffer[256];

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

            for (int i = 0; i < flight_count; i++) {

                if (strcmp(flights[i].id,
                           flight_id) == 0 &&
                    flights[i].admitted &&
                    !flights[i].completed) {

                    flights[i].completed = 1;
                    active_flights--;

                    sem_post(&runway_sem);

                    printf("[M2] Flight %s: %s. "
                           "Runway slot released.\n",
                           flight_id, status);

                    break;
                }
            }
        }

        line = strtok(NULL, "\n");
    }
}

/* Timer monitor thread */
static void *timer_thread(void *arg)
{
    (void)arg;

    while (!stop) {

        usleep(50000);

        if (timer_tick) {
            timer_tick = 0;
            refill_tokens();
        }
    }

    return NULL;
}

/* Main arrival queue manager */
static void run_queue_manager(int use_priority)
{
    while (!stop) {

        read_clearance();

        if (current_time == 0)
            printf("\n[M2] Arrival Queue Manager started.\n");

        while (!stop && active_flights < MAX_RUNWAY_SLOTS) {

            pthread_mutex_lock(&queue_mutex);

            int selected = select_flight(use_priority);

            if (selected == -1 ||
                radio_tokens < TOKENS_PER_FLIGHT) {

                pthread_mutex_unlock(&queue_mutex);
                break;
            }

            radio_tokens -= TOKENS_PER_FLIGHT;

            flights[selected].admitted = 1;
            active_flights++;

            pthread_mutex_unlock(&queue_mutex);

            sem_wait(&runway_sem);

            send_flight(selected);
        }

        int all_done = 1;

        for (int i = 0; i < flight_count; i++) {
            if (!flights[i].completed) {
                all_done = 0;
                break;
            }
        }

        if (all_done)
            break;

        usleep(100000);
        current_time++;
    }

    printf("\n[M2] Queue manager stopped.\n");
}

/* Main function */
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

    if (fifo_flights_fd < 0 ||
        fifo_cleared_fd < 0) {
        perror("FIFO open");
        return 1;
    }

    radio_tokens = TOKEN_CAPACITY;

    pthread_t timer_tid;

    pthread_create(&timer_tid, NULL,
                   timer_thread, NULL);

    printf("\nSelect scheduling algorithm:\n");
    printf("1. Shortest Job First (SJF)\n");
    printf("2. Priority + Aging\n");
    printf("Choice: ");

    int choice = 1;

    if (scanf("%d", &choice) != 1 ||
        (choice != 1 && choice != 2)) {
        printf("Invalid choice. Using SJF.\n");
        choice = 1;
    }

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
