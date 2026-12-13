
#include <stdio.h>

#include <stdlib.h>

#include <unistd.h>

#include <signal.h>

#include <sys/wait.h>



int main(void) {

    int fd[2];

    if (pipe(fd) == -1) {

        perror("pipe");

        exit(1);

    }



    pid_t pid = fork();

    if (pid == 0) {

        close(fd[0]);

        dup2(fd[1], STDOUT_FILENO);

        close(fd[1]);

        execl("./wxgen", "wxgen", (char *)NULL);

        perror("exec");

        _exit(1);

    }



    close(fd[1]);

    FILE *in = fdopen(fd[0], "r");

    char line[128];

    int n = 0;

    while (n < 5 && fgets(line, sizeof line, in)) {

        printf("reading: %s", line);

        n++;

    }

    kill(pid, SIGTERM);

    waitpid(pid, NULL, 0);

    return 0;

}

