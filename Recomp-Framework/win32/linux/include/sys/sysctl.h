// The one value of macOS's sysctl that convert32.c reads, for Linux: the size of the memory.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

static inline int sysctlbyname(const char *name, void *out, size_t *n, void *new_value, size_t new_size) {
    (void)new_value; (void)new_size;
    long pages = sysconf(_SC_PHYS_PAGES), size = sysconf(_SC_PAGESIZE);
    if (strcmp(name, "hw.memsize") || *n != sizeof(uint64_t) || pages <= 0 || size <= 0) return -1;
    *(uint64_t *)out = (uint64_t)pages * (uint64_t)size;
    return 0;
}
