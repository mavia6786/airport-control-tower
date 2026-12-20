
#define _DEFAULT_SOURCE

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
#include <limits.h>

#include "arrival_queue.h"

#define MAX_FLIGHTS 100
#define MAX_RUNWAY_SLOTS 3

#define FIFO_FLIGHTS "/tmp/atc_flights"
#define FIFO_CLEARED "/tmp/atc_cleared"

#define TOKEN_CAPACITY 20
#define TOKENS_PER_FLIGHT 2
#define TOKEN_REFILL_AMOUNT 1

#define CUSTOM_STACK_SIZE (256 * 1024)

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
static int gui_mode = 0;

static volatile sig_atomic_t stop = 0;
static volatile sig_atomic_t timer_tick = 0;
static volatile sig_atomic_t m1_disconnected = 0;

static pthread_mutex_t queue_mutex =
    PTHREAD_MUTEX_INITIALIZER;

static sem_t runway_sem;

static int fifo_flights_fd = -1;
static int fifo_cleared_fd = -1;

/* Track which FIFOs this process created */
static int fifo_flights_created = 0;
static int fifo_cleared_created = 0;

/* GUI event output */
static void gui_active_event(void)
{
    if (gui_mode)
        printf("GUI:ACTIVE %d\n", active_flights);
}

static void gui_started_event(const char *id)
{
    if (gui_mode)
        printf("GUI:STARTED %s\n", id);
}

static void gui_completed_event(const char *id)
{
    if (gui_mode)
        printf("GUI:COMPLETED %s\n", id);
}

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

/* Clean up FIFO resources */
static void cleanup_fifos(void)
{
    if (fifo_flights_fd >= 0) {
        close(fifo_flights_fd);
        fifo_flights_fd = -1;
    }

    if (fifo_cleared_fd >= 0) {
        close(fifo_cleared_fd);
        fifo_cleared_fd = -1;
    }

    if (fifo_flights_created) {
        if (unlink(FIFO_FLIGHTS) == 0 || errno == ENOENT)
            printf("[M2] Removed FIFO: %s\n", FIFO_FLIGHTS);

        fifo_flights_created = 0;
    }

    if (fifo_cleared_created) {
        if (unlink(FIFO_CLEARED) == 0 || errno == ENOENT)
            printf("[M2] Removed FIFO: %s\n", FIFO_CLEARED);

        fifo_cleared_created = 0;
    }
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

/* Select flight using Arrival Queue */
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
static int send_flight(int index)
{
    char message[128];

    snprintf(message, sizeof(message),
        "%s %d %d\n",
        flights[index].id,
        flights[index].service_time,
        TOKENS_PER_FLIGHT);

    size_t length = strlen(message);

    ssize_t result = write(
        fifo_flights_fd,
        message,
        length
    );

    if (result != (ssize_t)length) {

        int saved_errno = (result < 0) ? errno : EIO;

        if (saved_errno == EPIPE) {
            m1_disconnected = 1;

            printf("[M2] M1 disconnected (EPIPE). "
                   "Flight remains waiting.\n");
        }
        else {
            errno = saved_errno;
            perror("[M2] FIFO flight write");
        }

        pthread_mutex_lock(&queue_mutex);

        if (flights[index].state == ACTIVE) {

            flights[index].state = WAITING;
            flights[index].admitted = 0;

            active_flights--;

            radio_tokens += TOKENS_PER_FLIGHT;

            if (radio_tokens > TOKEN_CAPACITY)
                radio_tokens = TOKEN_CAPACITY;

            sem_post(&runway_sem);

            gui_active_event();
        }

        pthread_mutex_unlock(&queue_mutex);

        return 0;
    }

    printf("[M2] Flight %s sent to M1.\n",
           flights[index].id);

    gui_started_event(flights[index].id);

    return 1;
}

/* Process clearance messages from M1 */
static void read_clearance(void)
{
    static char pending[1024];
    static size_t pending_length = 0;

    char buffer[512];

    ssize_t n = read(
        fifo_cleared_fd,
        buffer,
        sizeof(buffer) - 1
    );

    if (n <= 0)
        return;

    if (pending_length + (size_t)n >= sizeof(pending)) {
        pending_length = 0;
    }

    memcpy(pending + pending_length, buffer, (size_t)n);
    pending_length += (size_t)n;
    pending[pending_length] = '\0';

    char *line_start = pending;
    char *newline;

    while ((newline = strchr(line_start, '\n')) != NULL) {

        *newline = '\0';

        char flight_id[20];
        char status[20];

        if (sscanf(line_start, "%19s %19s",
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

                        gui_completed_event(flight_id);
                        gui_active_event();
                    }

                    break;
                }
            }

            pthread_mutex_unlock(&queue_mutex);
        }

        line_start = newline + 1;
    }

    size_t remaining = strlen(line_start);

    memmove(pending, line_start, remaining);
    pending_length = remaining;
    pending[pending_length] = '\0';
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
        gui_active_event();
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
            gui_active_event();
        }

        flights[i].state = DIVERTED;
        flights[i].completed = 1;

        printf("[M2] Flight %s DIVERTED.\n", id);

        gui_completed_event(id);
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

/* Bandwidth timer thread */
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

/* Count unfinished flights */
static int count_unfinished(void)
{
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

    return unfinished;
}

/* Dispatch available flights */
static void dispatch_available(int use_priority)
{
    while (!stop &&
           !m1_disconnected &&
           active_flights < MAX_RUNWAY_SLOTS) {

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

        gui_active_event();

        pthread_mutex_unlock(&queue_mutex);

        send_flight(selected);
    }
}

/* Queue manager */
static void run_queue_manager(int use_priority)
{
    char command[128];

    /* GUI mode: no console input */
    if (gui_mode) {

        int time_counter = 0;

        while (!stop) {

            read_clearance();

            dispatch_available(use_priority);

            if (count_unfinished() == 0)
                break;

            usleep(100000);

            time_counter++;

            if (time_counter >= 10) {
                current_time++;
                time_counter = 0;
            }
        }

        return;
    }

    /* Original console mode */
    while (!stop) {

        read_clearance();

        dispatch_available(use_priority);

        printf("\n[M2] Command (HOLD/RESUME/DIVERT ID, or ENTER): ");
        fflush(stdout);

        if (fgets(command, sizeof(command), stdin) != NULL) {
            if (strcmp(command, "\n") != 0)
                process_command(command);
        }

        if (count_unfinished() == 0)
            break;

        current_time++;
    }
}

/* Main */
int main(int argc, char *argv[])
{
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);

    if (argc > 1 &&
        strcmp(argv[1], "--parser") == 0) {
        parser_process();
    }

    if (argc > 1 &&
        strcmp(argv[1], "--gui") == 0) {
        gui_mode = 1;
    }

    /* Prevent process termination when FIFO reader closes */
    signal(SIGPIPE, SIG_IGN);

    printf("====================================\n");
    printf(" AIRPORT CONTROL TOWER - M2 MODULE\n");
    printf(" Arrival Queue and Radio Bandwidth\n");
    printf("====================================\n");

    if (load_schedule() <= 0) {
        printf("[M2] No valid flights loaded.\n");
        return 1;
    }

    if (sem_init(&runway_sem, 0, MAX_RUNWAY_SLOTS) == -1) {
        perror("sem_init");
        return 1;
    }

    /* Install signal handlers */
    struct sigaction sa = {0};
    sa.sa_handler = timer_handler;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGALRM, &sa, NULL);

    struct sigaction si = {0};
    si.sa_handler = stop_handler;
    sigemptyset(&si.sa_mask);
    sigaction(SIGINT, &si, NULL);
    sigaction(SIGTERM, &si, NULL);

    /* Start periodic timer */
    struct itimerval timer = {0};

    timer.it_value.tv_usec = 100000;
    timer.it_interval.tv_usec = 100000;

    if (setitimer(ITIMER_REAL, &timer, NULL) == -1) {
        perror("setitimer");
        sem_destroy(&runway_sem);
        return 1;
    }

    /* Create flight FIFO */
    if (mkfifo(FIFO_FLIGHTS, 0666) == 0) {
        fifo_flights_created = 1;
    }
    else if (errno != EEXIST) {
        perror("mkfifo flights");
        sem_destroy(&runway_sem);
        return 1;
    }

    /* Create clearance FIFO */
    if (mkfifo(FIFO_CLEARED, 0666) == 0) {
        fifo_cleared_created = 1;
    }
    else if (errno != EEXIST) {
        perror("mkfifo cleared");

        cleanup_fifos();
        sem_destroy(&runway_sem);
        return 1;
    }

    /*
     * Open flight FIFO for writing.
     * Wait for M1 to open its reading end.
     */
    fifo_flights_fd = open(
        FIFO_FLIGHTS,
        O_WRONLY | O_NONBLOCK
    );

    while (fifo_flights_fd < 0 &&
           errno == ENXIO &&
           !stop) {

        usleep(100000);

        fifo_flights_fd = open(
            FIFO_FLIGHTS,
            O_WRONLY | O_NONBLOCK
        );
    }

    if (fifo_flights_fd < 0) {
        if (!stop)
            perror("FIFO flights open");

        cleanup_fifos();
        sem_destroy(&runway_sem);
        return 1;
    }

    /* Open clearance FIFO */
    fifo_cleared_fd = open(
        FIFO_CLEARED,
        O_RDWR | O_NONBLOCK
    );

    if (fifo_cleared_fd < 0) {
        perror("FIFO cleared open");

        cleanup_fifos();
        sem_destroy(&runway_sem);
        return 1;
    }

    printf("[M2] Both FIFO descriptors opened.\n");

    radio_tokens = TOKEN_CAPACITY;

    /*
     * Create bandwidth timer thread with
     * a custom, non-default stack size.
     */
    pthread_t timer_tid;
    pthread_attr_t thread_attr;

    int thread_result = pthread_attr_init(&thread_attr);

    if (thread_result != 0) {
        fprintf(stderr, "Thread attribute init: %s\n",
                strerror(thread_result));

        cleanup_fifos();
        sem_destroy(&runway_sem);
        return 1;
    }

    size_t custom_stack_size = CUSTOM_STACK_SIZE;

    if (custom_stack_size < PTHREAD_STACK_MIN)
        custom_stack_size = PTHREAD_STACK_MIN;

    thread_result = pthread_attr_setstacksize(
        &thread_attr,
        custom_stack_size
    );

    if (thread_result != 0) {
        fprintf(stderr, "Stack size error: %s\n",
                strerror(thread_result));

        pthread_attr_destroy(&thread_attr);
        cleanup_fifos();
        sem_destroy(&runway_sem);
        return 1;
    }

    thread_result = pthread_create(
        &timer_tid,
        &thread_attr,
        timer_thread,
        NULL
    );

    pthread_attr_destroy(&thread_attr);

    if (thread_result != 0) {
        fprintf(stderr, "Thread creation error: %s\n",
                strerror(thread_result));

        cleanup_fifos();
        sem_destroy(&runway_sem);
        return 1;
    }

    printf("[M2] Bandwidth thread created "
           "with custom 256 KB stack.\n");

    int choice = 1;

    if (!gui_mode) {
        printf("\nSelect scheduling algorithm:\n");
        printf("1. Shortest Job First\n");
        printf("2. Priority + Aging\n");
        printf("Choice: ");

        if (scanf("%d", &choice) != 1 ||
            (choice != 1 && choice != 2)) {
            choice = 1;
        }

        getchar();
    }
    else {
        printf("[M2] GUI mode: SJF scheduling selected.\n");
    }

    run_queue_manager(choice == 2);

    /* Begin shutdown */
    stop = 1;

    struct itimerval stop_timer = {0};

    if (setitimer(ITIMER_REAL, &stop_timer, NULL) == -1)
        perror("stop timer");

    pthread_join(timer_tid, NULL);

    cleanup_fifos();

    sem_destroy(&runway_sem);
    pthread_mutex_destroy(&queue_mutex);

    printf("\n[M2] Resources cleaned up.\n");

    return 0;
}
