// What the runtime uses from macOS's C library, for Linux. The build includes it first in every file of the runtime.
#pragma once
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <libgen.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <time.h>
#include <unistd.h>

#define st_mtimespec st_mtim
#define CLOCK_UPTIME_RAW CLOCK_MONOTONIC   // neither counts the time that the computer sleeps
static inline uint64_t clock_gettime_nsec_np(clockid_t id) {
    struct timespec t;
    clock_gettime(id, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
static inline int _NSGetExecutablePath(char *buf, uint32_t *n) {
    ssize_t k = readlink("/proc/self/exe", buf, *n);
    if (k < 0 || (uint32_t)k >= *n) return -1;
    buf[k] = 0;
    return 0;
}
// out has PATH_MAX or more characters on macOS; the callers here give 1024 or more
static inline char *rt_path_part(const char *path, char *out, char *(*part)(char *)) {
    char tmp[4096];
    if (strlen(path) >= sizeof tmp) { errno = ENAMETOOLONG; return NULL; }
    strcpy(tmp, path);
    char *r = part(tmp);
    if (strlen(r) >= 1024) { errno = ENAMETOOLONG; return NULL; }
    return strcpy(out, r);
}
static inline char *dirname_r(const char *path, char *out) { return rt_path_part(path, out, dirname); }
static inline char *basename_r(const char *path, char *out) { return rt_path_part(path, out, __xpg_basename); }

// host_sdl.c: the error message of rt_fatal_alert. 1 when it was shown
int rt_host_alert(const char *title, const char *text);
// paths.c: a path whose parts differ in case from the files on the disk gets the names of the files
void rt_fix_case(char *path, size_t n);
