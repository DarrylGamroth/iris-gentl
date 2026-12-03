#define _POSIX_C_SOURCE 200809L

#include "event_loop.h"

#include <stdio.h>
#include <uv.h>

typedef struct {
    capture_t capture;
    capture_result_t result;
} libuv_capture_t;

static bool check_uv(int status, const char *call)
{
    if (status == 0) return true;
    fprintf(stderr, "%s: %s\n", call, uv_strerror(status));
    return false;
}

static void on_timer(uv_timer_t *timer)
{
    libuv_capture_t *state = timer->data;
    state->result = poll_frames(&state->capture, uv_now(timer->loop));
    if (state->result != CAPTURE_PENDING)
        uv_close((uv_handle_t *)timer, NULL);
}

bool run_event_loop(iris_stream_t *stream)
{
    uv_loop_t loop;
    if (!check_uv(uv_loop_init(&loop), "uv_loop_init")) return false;

    libuv_capture_t state = {
        .capture = {.stream = stream, .deadline_ms = uv_now(&loop) + CAPTURE_TIMEOUT_MS},
    };
    uv_timer_t timer;
    if (check_uv(uv_timer_init(&loop, &timer), "uv_timer_init")) {
        timer.data = &state;
        if (!check_uv(uv_timer_start(&timer, on_timer, POLL_INTERVAL_MS, POLL_INTERVAL_MS),
                      "uv_timer_start"))
            uv_close((uv_handle_t *)&timer, NULL);

        // Keep the timer and its state alive until libuv finishes closing the handle.
        uv_run(&loop, UV_RUN_DEFAULT);
    }
    return check_uv(uv_loop_close(&loop), "uv_loop_close") && state.result == CAPTURE_DONE;
}
