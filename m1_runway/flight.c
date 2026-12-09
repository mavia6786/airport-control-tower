#include <stdio.h>
#include <unistd.h>

int main(int argc, char *argv[]) {
    if (argc < 3) {
        fprintf(stderr, "usage: flight <id> <ARRIVAL|DEPARTURE>\n");
        return 1;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);   /* har line foran pipe mein jaye */
    printf("%s %s APPROACH\n", argv[1], argv[2]);
    sleep(1);
    printf("%s %s ON_RUNWAY\n", argv[1], argv[2]);
    sleep(2);
    printf("%s %s CLEARED\n", argv[1], argv[2]);
    return 0;
}
