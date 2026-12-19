#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>

#define NFLIGHTS 3

int main(void) {
    const char *ids[NFLIGHTS]   = {"FL101", "FL202", "FL303"};
    const char *types[NFLIGHTS] = {"ARRIVAL", "DEPARTURE", "ARRIVAL"};
    pid_t pgid = 0;
    pid_t pids[NFLIGHTS];

    for (int i = 0; i < NFLIGHTS; i++) {
        pid_t p = fork();
        if (p < 0) {
            perror("fork");
            return 1;
        }
        if (p == 0) {
            /* Child: apni process group set karo */
            if (i == 0)
                setpgid(0, 0);
            else
                setpgid(0, pgid);

            execl("./flight", "flight", ids[i], types[i], (char *)NULL);
            perror("execl");
            _exit(1);
        }
        /* Parent: race condition avoid karne ke liye yahan bhi setpgid */
        if (i == 0) pgid = p;
        setpgid(p, pgid);
        pids[i] = p;
        printf("[group] started %s (pid=%d, pgid=%d)\n", ids[i], p, pgid);
    }

    sleep(1);
    printf("\n[group] >>> PAUSING all flights with killpg(SIGSTOP) <<<\n");
    if (killpg(pgid, SIGSTOP) == -1) perror("killpg SIGSTOP");
    sleep(2);

    printf("[group] >>> RESUMING all flights with killpg(SIGCONT) <<<\n");
    if (killpg(pgid, SIGCONT) == -1) perror("killpg SIGCONT");
    sleep(1);

    printf("[group] >>> CANCELLING all flights with killpg(SIGTERM) <<<\n");
    if (killpg(pgid, SIGTERM) == -1) perror("killpg SIGTERM");

    for (int i = 0; i < NFLIGHTS; i++) {
        int st;
        waitpid(pids[i], &st, 0);
        printf("[group] reaped pid=%d\n", pids[i]);
    }
    printf("[group] all flights cleaned up.\n");
    return 0;
}
