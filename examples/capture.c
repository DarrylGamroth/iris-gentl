#include "event_loop.h"

#include <stdio.h>
#include <stdlib.h>

bool check_iris(iris_status_t status, const char *call)
{
    if (status == IRIS_OK) return true;
    iris_error_t error = {0};
    if (status < 0) iris_last_error(&error);
    fprintf(stderr, "%s returned %d: %s\n", call, status, error.message ? error.message : "");
    return false;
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

    // Finish cleanup after the loop has stopped using the stream.
    if (stream) {
        if (!CHECK(iris_stream_stop(stream))) ok = false;
        if (!CHECK(iris_stream_close(&stream))) ok = false;
    }
    if (!stream && device && !CHECK(iris_device_close(&device))) ok = false;
    if (!device && context && !CHECK(iris_context_close(&context))) ok = false;

    if (ok) printf("Captured %d complete frames\n", TARGET_FRAMES);
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
