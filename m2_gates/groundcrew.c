#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>


int main(int argc, char *argv[]) {
    if (argc != 4) {
        fprintf(stderr, "usage: groundcrew <flight_id> <job_type> <duration>\n");
        return 1;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);

    char *flight_id = argv[1];
    char *job_type = argv[2];
    int duration = atoi(argv[3]);
    if (duration <= 0) {
        fprintf(stderr, "invalid duration\n");
        return 1;
    }
    printf("[groundcrew PID %d] Flight %s:%s started\n",
           getpid(), flight_id, job_type);
    sleep(duration);
    printf("[groundcrew PID %d] Flight %s:%s completed\n",
           getpid(), flight_id, job_type);
    return 0;

}
