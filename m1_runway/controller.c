#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>

#define NFLIGHTS 3

int main(void) {
    int fd[2];
    pid_t pids[NFLIGHTS];
    const char *ids[NFLIGHTS]   = {"FL101", "FL202", "FL303"};
    const char *types[NFLIGHTS] = {"ARRIVAL", "DEPARTURE", "ARRIVAL"};

    if (pipe(fd) == -1) { perror("pipe"); return 1; }

    for (int i = 0; i < NFLIGHTS; i++) {
        pids[i] = fork();
        if (pids[i] < 0) { perror("fork"); return 1; }
        if (pids[i] == 0) {                 /* child */
            close(fd[0]);                   /* read end nahi chahiye */
            dup2(fd[1], STDOUT_FILENO);     /* stdout -> pipe */
            close(fd[1]);
            execl("./flight", "flight", ids[i], types[i], (char *)NULL);
            perror("execl");                /* sirf exec fail ho to yahan aata hai */
            _exit(1);
        }
        printf("[controller] started %s (pid %d)\n", ids[i], pids[i]);
    }

    close(fd[1]);                           /* parent sirf parhega */

    char buf[256];
    FILE *in = fdopen(fd[0], "r");
    while (fgets(buf, sizeof buf, in) != NULL)
        printf("[controller] got: %s", buf);
    fclose(in);                             /* sab children khatam hone par EOF */

    for (int i = 0; i < NFLIGHTS; i++) {    /* sab ko reap karo */
        int status;
        waitpid(pids[i], &status, 0);
        printf("[controller] %s finished, exit code %d\n",
               ids[i], WEXITSTATUS(status));
    }
    return 0;
}
