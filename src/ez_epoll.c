#include <errno.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <unistd.h>

typedef struct ez_epoll_state_s {
    int epfd;
    int evfd;
    struct epoll_event *events;
} ez_epoll_state;

static eventfd_t CMD_STOP = 0xFF ;

static void ez_epoll_eventfd_cmd(ez_event_loop_t *eventLoop) {
    eventfd_t cmd = 0;
    ez_epoll_state *state = (ez_epoll_state *) eventLoop->apidata;

    int r = eventfd_read(state->evfd, &cmd);
    log_info("evfd:%d cmd: %ld, r:%d", state->evfd, cmd, r);

    if (cmd == CMD_STOP) {
        eventLoop->apidata->stop = 1;
    }
}

int ez_epoll_create(ez_event_loop_t *eventLoop) {
    ez_epoll_state *state = (ez_epoll_state *) ez_malloc(sizeof(ez_epoll_state));

    if (!state)
        return AE_ERR;
    state->events = (struct epoll_event *) ez_malloc(sizeof(struct epoll_event) * eventLoop->setsize);
    if (!state->events) {
        ez_free(state);
        return AE_ERR;
    }
    state->epfd = epoll_create1(EPOLL_CLOEXEC); /* 1024 is just a hint for the kernel */
    if (state->epfd == -1) {
        ez_free(state->events);
        ez_free(state);
        return AE_ERR;
    }

    state->evfd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (state->evfd == -1) {
        ez_free(state->events);
        ez_free(state);
        return AE_ERR;
    }

    eventLoop->apidata->data = state;
    return AE_OK;
}

void ez_epoll_delete(ez_event_loop_t *eventLoop) {
    ez_epoll_state *state = eventLoop->apidata->data;

    close(state->epfd);
    close(state->evfd);

    ez_free(state->events);
    ez_free(state);
}

int ez_epoll_add_event(ez_event_loop_t *eventLoop, int fd, int mask, int oldmask) {
    ez_epoll_state *state = eventLoop->apidata->data;
    struct epoll_event ee;
    /* If the fd was already monitored for some event, we need a MOD
     * operation. Otherwise we need an ADD operation. */
    int op = (oldmask == AE_NONE) ? EPOLL_CTL_ADD : EPOLL_CTL_MOD;

    ee.events = 0;
    mask |= oldmask; /* Merge old events */
    if (mask & AE_READABLE)
        ee.events |= EPOLLIN;
    if (mask & AE_WRITABLE)
        ee.events |= EPOLLOUT;
    ee.data.u64 = 0; /* avoid valgrind warning */
    ee.data.fd = fd;
    if (epoll_ctl(state->epfd, op, fd, &ee) == -1)
        return -1;
    return AE_OK;
}

void ez_epoll_del_event(ez_event_loop_t *eventLoop, int fd, int delmask, int oldmask) {
    ez_epoll_state *state = eventLoop->apidata->data;
    struct epoll_event ee;
    int mask = oldmask & (~delmask);

    ee.events = 0;
    if (mask & AE_READABLE)
        ee.events |= EPOLLIN;
    if (mask & AE_WRITABLE)
        ee.events |= EPOLLOUT;
    ee.data.u64 = 0; /* avoid valgrind warning */
    ee.data.fd = fd;
    if (mask != AE_NONE) {
        epoll_ctl(state->epfd, EPOLL_CTL_MOD, fd, &ee);
    } else {
        /* Note, Kernel < 2.6.9 requires a non null event pointer even for
         * EPOLL_CTL_DEL. */
        epoll_ctl(state->epfd, EPOLL_CTL_DEL, fd, &ee);
    }
}

void ez_epoll_stop(ez_event_loop_t *eventLoop) {
    ez_epoll_state *state = eventLoop->apidata->data;
    eventfd_write(state->evfd, CMD_STOP);
    log_info("write evfd:%d cmd: %ld", state->evfd, CMD_STOP);
    eventLoop->apidata->stop = 1;
}

void ez_epoll_before_poll(ez_event_loop_t *eventLoop) {
    ez_epoll_state *state = eventLoop->apidata->data;
    ez_epoll_add_event(eventLoop, state->evfd, AE_READABLE, AE_NONE);
}

void ez_epoll_after_poll(ez_event_loop_t *eventLoop) {
    ez_epoll_state *state = eventLoop->apidata->data;
    ez_epoll_del_event(eventLoop, state->evfd, AE_READABLE, AE_READABLE);
}

int ez_epoll_poll(ez_event_loop_t *eventLoop, int timeout) {
    ez_epoll_state *state = eventLoop->apidata->data;
    int retval, numevents = 0;
    int err;
    if (timeout < 0)
        timeout = -1;
    // timeout: 超时时间（毫秒）：
    // -1：无限阻塞，直到事件发生
    //  0：立即返回，即使无事件
    // >0：等待指定时长后超时返回
    do {
        retval = epoll_wait(state->epfd, state->events, eventLoop->setsize, timeout);
        // was interrupted try again.
    } while (retval == -1 && ((err = errno) == EINTR));

    if (retval > 0) {
        int j, i;

        numevents = retval;
        i = 0;
        for (j = 0; j < retval; j++) {
            struct epoll_event *e = state->events + j;
            int what = e->events;

            /* nginx 处理方式 */
            if ((what & (EPOLLERR | EPOLLHUP)) && (what & (EPOLLIN | EPOLLOUT)) == 0) {
                /*
                 * if the error events were returned without EPOLLIN or EPOLLOUT,
                 * then add these flags to handle the events at least in one
                 * active handler
                 */
                what |= EPOLLIN | EPOLLOUT;
            }
            /* libevent 处理方式 */
            // if (what & (EPOLLERR|EPOLLHUP)) {
            //      mask = AE_READABLE | AE_WRITABLE;
            //}

            int mask = 0;
            if (what & EPOLLIN)
                mask |= AE_READABLE;
            if (what & EPOLLOUT)
                mask |= AE_WRITABLE;

            if (!mask)
                continue;

            // do inner event fd command.
            if (e->data.fd == state->evfd) {
                ez_epoll_eventfd_cmd(eventLoop);
                --numevents; // 却掉eventfd数.
                continue;
            }

            eventLoop->fired[i].fd = e->data.fd;
            eventLoop->fired[i].mask = mask;
            ++i;
        }
    }
    return numevents;
}

static ez_event_api_t module = {
        .name = "epoll",
        .data = NULL,
        .stop = 0,
        .create = ez_epoll_create,
        .delete = ez_epoll_delete,

        .before = ez_epoll_before_poll,
        .run_poll = ez_epoll_poll,
        .after = ez_epoll_after_poll,
        .stop_poll = ez_epoll_stop,

        .add_event = ez_epoll_add_event,
        .del_event = ez_epoll_del_event
};