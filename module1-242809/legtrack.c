/* legtrack - M1 child process, one per leg slice (started with fork + exec).
 *
 *   legtrack <feed> <leg_base> <start> <slice_len> <out> <rate_Bps>
 *
 * Copies bytes [leg_base+start, leg_base+start+slice_len) of the mock radar
 * feed into <out> at offset <start>, throttled to <rate_Bps>. After every chunk
 * it writes "P <bytes_done_in_leg>" on stdout; stdout is the pipe the engine's
 * progress-reader thread reads ("radar bytes" pipe of the spec). */
#define _DEFAULT_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#define CHUNK 1024

static int write_all(int fd, const char *p, long n)
{
    while (n > 0) {
        ssize_t w = write(fd, p, (size_t)n);
        if (w < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        p += w;
        n -= w;
    }
    return 0;
}

int main(int argc, char *argv[])
{
    if (argc < 7) {
        fprintf(stderr, "usage: legtrack feed leg_base start slice_len out rate_Bps\n");
        return 64;
    }
    const char *feed = argv[1];
    long base  = atol(argv[2]);
    long start = atol(argv[3]);
    long len   = atol(argv[4]);
    const char *out = argv[5];
    long rate  = atol(argv[6]);
    if (rate < 256) rate = 256;

    int in = open(feed, O_RDONLY);
    if (in < 0) { perror("legtrack: open feed"); return 2; }
    int fd = open(out, O_WRONLY | O_CREAT, 0644);
    if (fd < 0) { perror("legtrack: open out"); return 2; }
    if (lseek(in, base + start, SEEK_SET) < 0 || lseek(fd, start, SEEK_SET) < 0) {
        perror("legtrack: lseek");
        return 2;
    }

    char buf[CHUNK];
    long copied = 0;
    while (copied < len) {
        long want = len - copied < CHUNK ? len - copied : CHUNK;
        ssize_t n = read(in, buf, (size_t)want);
        if (n <= 0) { fprintf(stderr, "legtrack: short read from feed\n"); return 3; }
        if (write_all(fd, buf, n) < 0) { perror("legtrack: write"); return 4; }
        copied += n;
        printf("P %ld\n", start + copied);
        fflush(stdout);
        if (copied < len)
            usleep((useconds_t)(1000000.0 * (double)n / (double)rate));
    }
    close(fd);
    close(in);
    return 0;
}
