// One descriptor for Blood UI to watch: an epoll set holding the X connection, D-Bus, timers,
// the instance socket and an eventfd that stays readable while events wait for the app.
#include "linux.h"

#include "dbus.h"

#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/timerfd.h>
#include <unistd.h>

#define WATCH_CAP 32

typedef struct {
    int fd;
    bool timer;
    SonaReady ready;
    void *ctx;
} Watch;

static int loop = -1;
static int waiting = -1; // readable while the queue holds events
static Watch watches[WATCH_CAP];

static Watch *watch_of(int fd) {
    for (int i = 0; i < WATCH_CAP; i++) {
        if (watches[i].ready && watches[i].fd == fd) return &watches[i];
    }
    return NULL;
}

void sona_loop_wake(void) {
    uint64_t one = 1;
    if (waiting >= 0 && write(waiting, &one, sizeof one) < 0) return; // already readable
}

int sona_loop_open(void) {
    if (loop >= 0) return loop;
    loop = epoll_create1(EPOLL_CLOEXEC);
    if (loop < 0) return -1;
    waiting = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (waiting >= 0) {
        struct epoll_event event = { .events = EPOLLIN, .data.fd = waiting };
        epoll_ctl(loop, EPOLL_CTL_ADD, waiting, &event);
    }
    sona_events_on_push(sona_loop_wake);
    if (!sona_events_empty()) sona_loop_wake();
    return loop;
}

bool sona_loop_watch(int fd, SonaReady ready, void *ctx) {
    if (loop < 0 || fd < 0) return false;
    for (int i = 0; i < WATCH_CAP; i++) {
        if (watches[i].ready) continue;
        struct epoll_event event = { .events = EPOLLIN, .data.fd = fd };
        if (epoll_ctl(loop, EPOLL_CTL_ADD, fd, &event) != 0) return false;
        watches[i] = (Watch){ fd, false, ready, ctx };
        return true;
    }
    return false;
}

void sona_loop_unwatch(int fd) {
    Watch *watch = watch_of(fd);
    if (!watch) return;
    epoll_ctl(loop, EPOLL_CTL_DEL, fd, NULL);
    watch->ready = NULL;
}

int sona_loop_timer(int ms, SonaReady tick, void *ctx) {
    int timer = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
    if (timer < 0) return -1;
    struct itimerspec every = { { ms / 1000, (ms % 1000) * 1000000L }, { ms / 1000, (ms % 1000) * 1000000L } };
    if (timerfd_settime(timer, 0, &every, NULL) != 0 || !sona_loop_watch(timer, tick, ctx)) {
        close(timer);
        return -1;
    }
    watch_of(timer)->timer = true;
    return timer;
}

void sona_loop_cancel(int timer) {
    if (timer < 0 || !watch_of(timer)) return;
    sona_loop_unwatch(timer);
    close(timer);
}

void sona_loop_pump(void) {
    if (loop >= 0) {
        struct epoll_event ready[WATCH_CAP + 1];
        int n = epoll_wait(loop, ready, WATCH_CAP + 1, 0);
        for (int i = 0; i < n; i++) {
            Watch *watch = watch_of(ready[i].data.fd);
            if (!watch) continue;
            if (watch->timer) {
                uint64_t fired;
                if (read(watch->fd, &fired, sizeof fired) != sizeof fired) continue;
            }
            watch->ready(watch->ctx);
        }
    }
    // Events read along with an earlier reply wait inside xcb and libdbus, not on their descriptors.
    sona_x_dispatch();
    sona_dbus_dispatch();
}

uint64_t sona_next_event(uint8_t *out, size_t cap) {
    if (sona_events_empty()) sona_loop_pump();
    size_t len = sona_events_pop(out, cap);
    if (sona_events_empty() && waiting >= 0) {
        uint64_t count;
        if (read(waiting, &count, sizeof count) < 0) return len; // nothing to clear
    }
    return len;
}
