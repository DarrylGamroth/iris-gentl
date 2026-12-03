#include "event_loop.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/epoll.h>

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t backlog = PTHREAD_COND_INITIALIZER;
static bool frames_queued;
static unsigned receive_calls;
static unsigned ready_turns;

iris_status_t __real_iris_stream_wait_frame(iris_stream_t *, uint64_t, iris_frame_t *);
iris_status_t __real_iris_stream_stop(iris_stream_t *);
int __real_epoll_wait(int, struct epoll_event *, int, int);

iris_status_t __wrap_iris_stream_wait_frame(iris_stream_t *stream, uint64_t timeout_ms,
                                          iris_frame_t *frame)
{
    // The mock has frames ready. The third receive starts after two enqueues.
    if (++receive_calls == 3) {
        pthread_mutex_lock(&mutex);
        frames_queued = true;
        pthread_cond_signal(&backlog);
        pthread_mutex_unlock(&mutex);
    }
    return __real_iris_stream_wait_frame(stream, timeout_ms, frame);
}

int __wrap_epoll_wait(int epoll_fd, struct epoll_event *events, int max_events, int timeout)
{
    if (ready_turns == 0) {
        pthread_mutex_lock(&mutex);
        while (!frames_queued) pthread_cond_wait(&backlog, &mutex);
        pthread_mutex_unlock(&mutex);
    }
    const int ready = __real_epoll_wait(epoll_fd, events, max_events, timeout);
    if (ready > 0) ++ready_turns;
    return ready;
}

iris_status_t __wrap_iris_stream_stop(iris_stream_t *stream)
{
    if (ready_turns != TARGET_FRAMES) {
        fprintf(stderr, "Expected %d epoll ready turns, got %u\n", TARGET_FRAMES, ready_turns);
        abort();
    }
    return __real_iris_stream_stop(stream);
}
