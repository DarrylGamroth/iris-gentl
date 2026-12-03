#define _POSIX_C_SOURCE 200809L

#include "event_loop.h"

#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <time.h>
#include <unistd.h>

enum { QUEUE_CAPACITY = 4, FRAME_WAIT_MS = 250 };

typedef struct {
    iris_stream_t *stream;
    int ready_fd;
    pthread_mutex_t mutex;
    pthread_cond_t space;
    iris_frame_t frames[QUEUE_CAPACITY];
    size_t head;
    size_t count;
    bool stopping;
    bool reader_done;
    bool reader_ok; // Written by the reader and checked after join.
} frame_queue_t;

typedef enum { QUEUE_EMPTY, QUEUE_FRAME, QUEUE_FD_ERROR } pop_result_t;

static bool notify(int fd)
{
    int result;
    do {
        result = eventfd_write(fd, 1);
    } while (result < 0 && errno == EINTR);
    if (result == 0) return true;
    perror("eventfd_write");
    return false;
}

static bool clear_notification(int fd)
{
    eventfd_t count;
    int result;
    do {
        result = eventfd_read(fd, &count);
    } while (result < 0 && errno == EINTR);
    if (result == 0) return true;
    perror("eventfd_read");
    return false;
}

static bool wait_for_space(frame_queue_t *queue)
{
    pthread_mutex_lock(&queue->mutex);
    while (queue->count == QUEUE_CAPACITY && !queue->stopping)
        pthread_cond_wait(&queue->space, &queue->mutex);
    const bool running = !queue->stopping;
    pthread_mutex_unlock(&queue->mutex);
    return running;
}

static void *read_frames(void *data)
{
    frame_queue_t *queue = data;
    bool ok = true;
    while (wait_for_space(queue)) {
        iris_frame_t frame = {0};
        const iris_status_t status = iris_stream_wait_frame(queue->stream, FRAME_WAIT_MS, &frame);
        if (status == IRIS_TIMEOUT) continue;
        if (status == IRIS_STOPPED) break;
        if (!check_iris(status, "iris_stream_wait_frame")) {
            ok = false;
            break;
        }

        // Only this thread adds frames, so the space checked above is still available.
        pthread_mutex_lock(&queue->mutex);
        const size_t tail = (queue->head + queue->count) % QUEUE_CAPACITY;
        queue->frames[tail] = frame;
        ++queue->count;
        // Keep the FD readable while the queue has work.
        if (queue->count == 1) ok = notify(queue->ready_fd);
        pthread_mutex_unlock(&queue->mutex);
        if (!ok) break;
    }
    // Keep the FD readable on exit, including after the last frame is popped.
    pthread_mutex_lock(&queue->mutex);
    queue->reader_done = true;
    queue->reader_ok = notify(queue->ready_fd) && ok;
    pthread_mutex_unlock(&queue->mutex);
    return NULL;
}

// During dispatch, report whether the queue still has frames. After join,
// the caller passes NULL to return any remaining frames without using the FD.
static pop_result_t pop_frame(frame_queue_t *queue, iris_frame_t *frame, bool *more)
{
    pthread_mutex_lock(&queue->mutex);
    pop_result_t result = QUEUE_EMPTY;
    if (queue->count == 1 && more && !queue->reader_done &&
        !clear_notification(queue->ready_fd)) {
        // Leave the borrow in the queue for teardown.
        result = QUEUE_FD_ERROR;
    } else if (queue->count != 0) {
        // Clearing readiness and removing the last frame share the mutex with
        // enqueue and notify, so the next empty-to-nonempty transition wakes epoll.
        *frame = queue->frames[queue->head];
        queue->head = (queue->head + 1) % QUEUE_CAPACITY;
        --queue->count;
        if (more) *more = queue->count != 0;
        pthread_cond_signal(&queue->space);
        result = QUEUE_FRAME;
    }
    pthread_mutex_unlock(&queue->mutex);
    return result;
}

static int64_t monotonic_ms(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == 0)
        return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
    perror("clock_gettime");
    return -1;
}

static bool dispatch_frames(int epoll_fd, frame_queue_t *queue)
{
    const int64_t start = monotonic_ms();
    if (start < 0) return false;
    const int64_t deadline = start + CAPTURE_TIMEOUT_MS;
    size_t complete = 0;
    while (complete < TARGET_FRAMES) {
        const int64_t now = monotonic_ms();
        if (now < 0) return false;
        if (now >= deadline) break;

        struct epoll_event event;
        const int ready = epoll_wait(epoll_fd, &event, 1, (int)(deadline - now));
        if (ready == 0) break;
        if (ready < 0) {
            if (errno == EINTR) continue;
            perror("epoll_wait");
            return false;
        }
        // Bound work per turn even if the reader is adding frames. Any frames
        // left in the queue keep level-triggered epoll ready for the next turn.
        for (size_t i = 0; i < QUEUE_CAPACITY && complete < TARGET_FRAMES; ++i) {
            iris_frame_t frame;
            bool more;
            const pop_result_t result = pop_frame(queue, &frame, &more);
            if (result == QUEUE_FD_ERROR) return false;
            if (result == QUEUE_EMPTY) {
                fputs("Capture reader exited\n", stderr);
                return false;
            }
            if (frame.status == IRIS_FRAME_COMPLETE) {
                // Process frame.data here, while the buffer is borrowed.
                printf("Frame %zu (%" PRIu64 "x%" PRIu64 ", %zu bytes)\n",
                       ++complete, frame.width, frame.height, frame.image_size);
            }
            if (!CHECK(iris_stream_release_frame(queue->stream, &frame))) return false;
            if (!more) break;
        }
    }
    if (complete == TARGET_FRAMES) return true;
    fprintf(stderr, "Capture timed out after %zu complete frames\n", complete);
    return false;
}

static bool run_reader(int epoll_fd, frame_queue_t *queue)
{
    struct epoll_event event = {.events = EPOLLIN, .data.fd = queue->ready_fd};
    if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, queue->ready_fd, &event) < 0) {
        perror("epoll_ctl");
        return false;
    }
    pthread_t reader;
    int status = pthread_create(&reader, NULL, read_frames, queue);
    if (status != 0) {
        fprintf(stderr, "pthread_create: %s\n", strerror(status));
        return false;
    }
    bool ok = dispatch_frames(epoll_fd, queue);

    // Wake the reader whether it is waiting for queue space or for a frame.
    pthread_mutex_lock(&queue->mutex);
    queue->stopping = true;
    pthread_cond_signal(&queue->space);
    pthread_mutex_unlock(&queue->mutex);
    if (!CHECK(iris_stream_stop(queue->stream))) ok = false;
    status = pthread_join(reader, NULL);
    if (status != 0) {
        fprintf(stderr, "pthread_join: %s\n", strerror(status));
        abort(); // The reader may still be using the queue.
    }
    iris_frame_t frame;
    while (pop_frame(queue, &frame, NULL) == QUEUE_FRAME) {
        if (!CHECK(iris_stream_release_frame(queue->stream, &frame))) ok = false;
    }
    return ok && queue->reader_ok;
}

bool run_event_loop(iris_stream_t *stream)
{
    const int ready_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (ready_fd < 0) {
        perror("eventfd");
        return false;
    }
    const int epoll_fd = epoll_create1(EPOLL_CLOEXEC);
    if (epoll_fd < 0) {
        perror("epoll_create1");
        close(ready_fd);
        return false;
    }
    frame_queue_t queue = {
        .stream = stream,
        .ready_fd = ready_fd,
        .mutex = PTHREAD_MUTEX_INITIALIZER,
        .space = PTHREAD_COND_INITIALIZER,
    };
    const bool ok = run_reader(epoll_fd, &queue);
    pthread_cond_destroy(&queue.space);
    pthread_mutex_destroy(&queue.mutex);
    close(epoll_fd);
    close(ready_fd);
    return ok;
}
