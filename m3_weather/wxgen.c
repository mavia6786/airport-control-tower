#include <stdio.h>

#include <stdlib.h>

#include <unistd.h>



int main(void) {

    const char *states[] = {"CLEAR", "RAIN", "FOG", "STORM"};

    srand(getpid());

    for (;;) {

        int s = rand() % 4;

        int vis = (s == 0) ? 10 : (s == 1) ? 6 : (s == 2) ? 1 : 2;

        int wind = (s == 3) ? 40 + rand() % 30 : 5 + rand() % 20;

        printf("%s %d %d\n", states[s], vis, wind);

        fflush(stdout);

        sleep(2);

    }

}

