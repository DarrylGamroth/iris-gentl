#ifndef IRIS_EXAMPLE_EVENT_LOOP_H
#define IRIS_EXAMPLE_EVENT_LOOP_H

#include <iris.h>
#include <stdbool.h>

enum { POLL_INTERVAL_MS = 5, CAPTURE_TIMEOUT_MS = 5000 };

typedef struct {
    iris_stream_t *stream;
    uint64_t deadline_ms;
    size_t complete;
} capture_t;

typedef enum { CAPTURE_PENDING, CAPTURE_DONE, CAPTURE_FAILED } capture_result_t;

capture_result_t poll_frames(capture_t *capture, uint64_t now_ms);
bool run_event_loop(iris_stream_t *stream);

#endif
