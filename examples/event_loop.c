#include "event_loop.h"

#include <stdio.h>
#include <stdlib.h>

enum { TARGET_FRAMES = 8, FRAMES_PER_POLL = 4 };

static bool check_iris(iris_status_t status, const char *call)
{
    if (status == IRIS_OK) return true;
    iris_error_t error = {0};
    if (status < 0) iris_last_error(&error);
    fprintf(stderr, "%s returned %d: %s\n", call, status, error.message ? error.message : "");
    return false;
}

#define CHECK(call) check_iris((call), #call)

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

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "Usage: %s CTI SERIAL\n", argv[0]);
        return EXIT_FAILURE;
    }

    iris_context_t *context = NULL;
    iris_device_t *device = NULL;
    iris_stream_t *stream = NULL;
    const iris_device_selector_t selector = {.producer = argv[1], .serial_number = argv[2]};
    bool ok = CHECK(iris_context_create(&context)) &&
              CHECK(iris_device_open(context, &selector, IRIS_DEVICE_CONTROL, 1000, &device)) &&
              CHECK(iris_stream_open(device, 0, &stream)) &&
              CHECK(iris_stream_start(stream, NULL)) &&
              run_event_loop(stream);

    // The timer has been removed, and each poll has returned all its buffers.
    if (stream) {
        if (!CHECK(iris_stream_stop(stream))) ok = false;
        if (!CHECK(iris_stream_close(&stream))) ok = false;
    }
    if (!stream && device && !CHECK(iris_device_close(&device))) ok = false;
    if (!device && context && !CHECK(iris_context_close(&context))) ok = false;

    if (ok) printf("Captured %d complete frames\n", TARGET_FRAMES);
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
