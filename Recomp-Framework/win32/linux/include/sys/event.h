// The part of macOS's kqueue that convert32.c uses, the end of a child process, for Linux: epoll and pidfd.
#pragma once
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/epoll.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#define EVFILT_PROC 1
#define EV_ADD 1
#define EV_ONESHOT 2
#define NOTE_EXIT 1
struct kevent { uintptr_t ident; void *udata; };
#define EV_SET(e, id, filter, flags, fflags, data, u) (*(e) = (struct kevent){(id), (u)})
typedef struct { int fd; void *udata; } KqWatch;

static inline int kqueue(void) { return epoll_create1(EPOLL_CLOEXEC); }
// adds a process (in), or waits for one that ends (out)
static inline int kevent(int kq, const struct kevent *in, int nin, struct kevent *out, int nout, const struct timespec *wait) {
    if (nin) {
        KqWatch *w = malloc(sizeof *w);
        if (!w) return -1;
        *w = (KqWatch){(int)syscall(SYS_pidfd_open, (pid_t)in->ident, 0), in->udata};
        struct epoll_event e = {.events = EPOLLIN, .data.ptr = w};
        if (w->fd >= 0 && epoll_ctl(kq, EPOLL_CTL_ADD, w->fd, &e) == 0) return 0;
        int err = errno;
        if (w->fd >= 0) close(w->fd);
        free(w);
        errno = err;
        return -1;
    }
    struct epoll_event e;
    int n = nout ? epoll_wait(kq, &e, 1, (int)(wait->tv_sec * 1000 + wait->tv_nsec / 1000000)) : 0;
    if (n == 1) {
        KqWatch *w = e.data.ptr;
        out->udata = w->udata;
        epoll_ctl(kq, EPOLL_CTL_DEL, w->fd, NULL);
        close(w->fd);
        free(w);
    }
    return n;
}
