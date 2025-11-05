#include "ez_log.h"
#include "ez_malloc.h"
#include "ez_net.h"
#include <stdlib.h>
#include <sys/types.h>
#include <sys/event.h>
#include <sys/time.h>
#include <errno.h>
#include <string.h>

typedef struct ezApiState {
    int kqfd;
    struct kevent *events;

    /* Events mask for merge read and write event.
     * To reduce memory consumption, we use 2 bits to store the mask
     * of an event, so that 1 byte will store the mask of 4 events. */
    char *eventsMask;
} ezApiState;
#define EVENT_MASK_MALLOC_SIZE(sz) (((sz) + 3) / 4)
#define EVENT_MASK_OFFSET(fd) ((fd) % 4 * 2)
#define EVENT_MASK_ENCODE(fd, mask) (((mask)&0x3) << EVENT_MASK_OFFSET(fd))

static inline int getEventMask(const char *eventsMask, int fd) {
    return (eventsMask[fd / 4] >> EVENT_MASK_OFFSET(fd)) & 0x3;
}

static inline void addEventMask(char *eventsMask, int fd, int mask) {
    eventsMask[fd / 4] |= EVENT_MASK_ENCODE(fd, mask);
}

static inline void resetEventMask(char *eventsMask, int fd) {
    eventsMask[fd / 4] &= ~EVENT_MASK_ENCODE(fd, 0x3);
}

static int api_kq_create(ez_event_loop_t *eventLoop) {
    ezApiState *state = ez_malloc(sizeof(ezApiState));

    if (!state)
        return -1;
    state->events = ez_malloc(sizeof(struct kevent) * eventLoop->setsize);
    if (!state->events) {
        ez_free(state);
        return -1;
    }
    state->kqfd = kqueue();
    if (state->kqfd == -1) {
        ez_free(state->events);
        ez_free(state);
        return -1;
    }
    ez_net_set_closexec(state->kqfd);
    state->eventsMask = ez_malloc(EVENT_MASK_MALLOC_SIZE(eventLoop->setsize));
    memset(state->eventsMask, 0, EVENT_MASK_MALLOC_SIZE(eventLoop->setsize));
    eventLoop->apidata = state;
    return 0;
}

//static int ezApiResize(ez_event_loop_t *eventLoop, int setsize) {
//    ezApiState *state = eventLoop->apidata;
//
//    state->events = ez_realloc(state->events, sizeof(struct kevent) * setsize);
//    state->eventsMask = ez_realloc(state->eventsMask, EVENT_MASK_MALLOC_SIZE(setsize));
//    memset(state->eventsMask, 0, EVENT_MASK_MALLOC_SIZE(setsize));
//    return 0;
//}

static void api_kq_delete(ez_event_loop_t *eventLoop) {
    ezApiState *state = eventLoop->apidata;

    close(state->kqfd);
    ez_free(state->events);
    ez_free(state->eventsMask);
    ez_free(state);
}

static int api_kq_add_event(ez_event_loop_t *eventLoop, int fd, int mask, int oldmask) {
    ezApiState *state = eventLoop->apidata;
    struct kevent ke;

    if (mask & AE_READABLE) {
        EV_SET(&ke, fd, EVFILT_READ, EV_ADD, 0, 0, NULL);
        if (kevent(state->kqfd, &ke, 1, NULL, 0, NULL) == -1)
            return -1;
    }
    if (mask & AE_WRITABLE) {
        EV_SET(&ke, fd, EVFILT_WRITE, EV_ADD, 0, 0, NULL);
        if (kevent(state->kqfd, &ke, 1, NULL, 0, NULL) == -1)
            return -1;
    }
    return 0;
}

static void api_kq_del_event(ez_event_loop_t *eventLoop, int fd, int mask, int oldmask) {
    ezApiState *state = eventLoop->apidata;
    struct kevent ke;

    if (mask & AE_READABLE) {
        EV_SET(&ke, fd, EVFILT_READ, EV_DELETE, 0, 0, NULL);
        kevent(state->kqfd, &ke, 1, NULL, 0, NULL);
    }
    if (mask & AE_WRITABLE) {
        EV_SET(&ke, fd, EVFILT_WRITE, EV_DELETE, 0, 0, NULL);
        kevent(state->kqfd, &ke, 1, NULL, 0, NULL);
    }
}

static int api_kq_poll(ez_event_loop_t *eventLoop, int mstime) {
    ezApiState *state = eventLoop->apidata;
    int retval, numevents = 0;

    // timeout: 超时时间（毫秒）：
    // -1：无限阻塞，直到事件发生
    //  0：立即返回，即使无事件
    // >0：等待指定时长后超时返回
    //
    if (mstime >= 0) {
        struct timespec timeout;
        timeout.tv_sec = mstime / 1000;
        timeout.tv_nsec = (mstime % 1000) * 1000000;
        retval = kevent(state->kqfd, NULL, 0, state->events, eventLoop->setsize, &timeout);
    } else {
        // kevent timeout 传递NULL时，无限等待
        retval = kevent(state->kqfd, NULL, 0, state->events, eventLoop->setsize, NULL);
    }

    if (retval > 0) {
        int j;

        /* Normally we execute the read event first and then the write event.
         * When the barrier is set, we will do it reverse.
         *
         * However, under kqueue, read and write events would be separate
         * events, which would make it impossible to control the order of
         * reads and writes. So we store the event's mask we've got and merge
         * the same fd events later. */
        for (j = 0; j < retval; j++) {
            struct kevent *e = state->events + j;
            int fd = e->ident;
            int mask = 0;

            if (e->filter == EVFILT_READ)
                mask = AE_READABLE;
            else if (e->filter == EVFILT_WRITE)
                mask = AE_WRITABLE;
            addEventMask(state->eventsMask, fd, mask);
        }

        /* Re-traversal to merge read and write events, and set the fd's mask to
         * 0 so that events are not added again when the fd is encountered again. */
        numevents = 0;
        for (j = 0; j < retval; j++) {
            struct kevent *e = state->events + j;
            int fd = e->ident;
            int mask = getEventMask(state->eventsMask, fd);

            if (mask) {
                eventLoop->fired[numevents].fd = fd;
                eventLoop->fired[numevents].mask = mask;
                resetEventMask(state->eventsMask, fd);
                numevents++;
            }
        }
    } else if (retval == -1 && errno != EINTR) {
        log_error("aeApiPoll: kevent, %s", strerror(errno));
        exit(errno);
    }

    return numevents;
}

static void api_kq_stop(ez_event_loop_t *eventLoop) {
    eventLoop->stop = 1;
}

static ez_event_api_t module = {
        .name = "kqueue",
        .create = api_kq_create,
        .delete = api_kq_delete,

        .before = NULL,
        .do_poll = api_kq_poll,
        .after = NULL,
        .stop_poll = api_kq_stop,

        .add_event = api_kq_add_event,
        .del_event = api_kq_del_event
};