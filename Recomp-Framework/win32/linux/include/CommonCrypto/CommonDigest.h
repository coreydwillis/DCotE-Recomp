// macOS's SHA-256 function, for Linux: the one of FFmpeg.
#pragma once
#include <libavutil/mem.h>
#include <libavutil/sha.h>
#include <stdint.h>
#include <string.h>

#define CC_SHA256_DIGEST_LENGTH 32
typedef uint32_t CC_LONG;
static inline unsigned char *CC_SHA256(const void *data, CC_LONG n, unsigned char *md) {
    struct AVSHA *s = av_sha_alloc();
    memset(md, 0, CC_SHA256_DIGEST_LENGTH);
    if (s && av_sha_init(s, 256) == 0) { av_sha_update(s, data, n); av_sha_final(s, md); }
    av_free(s);
    return md;
}
