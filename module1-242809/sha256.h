/* sha256.h - small SHA-256 (FIPS 180-4) used by M1 to compute the expected
 * checksum of each leg's byte range in the mock radar feed. */
#ifndef SHA256_H
#define SHA256_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t h[8];
    uint64_t total;
    uint8_t  buf[64];
    size_t   n;
} sha256_ctx;

void sha256_init(sha256_ctx *c);
void sha256_update(sha256_ctx *c, const void *data, size_t len);
void sha256_final(sha256_ctx *c, uint8_t out[32]);
void sha256_to_hex(const uint8_t d[32], char hex[65]);

/* hash bytes [off, off+len) of a file; returns 0 on success, -1 on error */
int sha256_file_range(const char *path, long off, long len, char hex[65]);

#endif
