#include "event_loop.h"

#include <stdio.h>

enum { FRAMES_PER_POLL = 4 };

static void count_complete(void *client_data, const iris_frame_t *frame)
{
    capture_t *capture = client_data;
    if (frame->status == IRIS_FRAME_COMPLETE) {
        // Process frame->data here or copy it before the callback returns.
        ++capture->complete;
    }
}

capture_result_t poll_frames(capture_t *capture, uint64_t now_ms)
{
    if (now_ms >= capture->deadline_ms) {
        fprintf(stderr, "Capture timed out after %zu complete frames\n", capture->complete);
        return CAPTURE_FAILED;
    }

    const size_t remaining = TARGET_FRAMES - capture->complete;
    const size_t limit = remaining < FRAMES_PER_POLL ? remaining : FRAMES_PER_POLL;
    size_t delivered = 0;
    const iris_status_t status =
        iris_stream_poll(capture->stream, count_complete, capture, limit, &delivered);
    if (status == IRIS_BUSY) return CAPTURE_PENDING;
    if (!check_iris(status, "iris_stream_poll")) return CAPTURE_FAILED;
    return capture->complete == TARGET_FRAMES ? CAPTURE_DONE : CAPTURE_PENDING;
}
