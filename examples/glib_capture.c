#include "event_loop.h"

#include <glib.h>

typedef struct {
    GMainLoop *loop;
    capture_t capture;
    capture_result_t result;
} glib_capture_t;

static gboolean on_timer(gpointer data)
{
    glib_capture_t *state = data;
    state->result = poll_frames(&state->capture, g_get_monotonic_time() / 1000);
    if (state->result == CAPTURE_PENDING) return G_SOURCE_CONTINUE;

    g_main_loop_quit(state->loop);
    return G_SOURCE_REMOVE;
}

bool run_event_loop(iris_stream_t *stream)
{
    GMainLoop *loop = g_main_loop_new(NULL, FALSE);
    glib_capture_t state = {
        .loop = loop,
        .capture = {.stream = stream, .deadline_ms = g_get_monotonic_time() / 1000 + CAPTURE_TIMEOUT_MS},
    };
    GSource *timer = g_timeout_source_new(POLL_INTERVAL_MS);
    g_source_set_callback(timer, on_timer, &state, NULL);
    g_source_attach(timer, g_main_loop_get_context(loop));
    g_main_loop_run(loop);

    g_source_destroy(timer);
    g_source_unref(timer);
    g_main_loop_unref(loop);
    return state.result == CAPTURE_DONE;
}
