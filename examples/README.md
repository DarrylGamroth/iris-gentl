# Iris GenTL examples

Run these examples from the repository root. After building from source, the
programs are in `build/examples` and the mock CTI is in `build`. [Build instructions](../README.md)

| Task | Example | Works with the mock CTI |
| --- | --- | --- |
| Discover a device and acquire your first frames | [Quick start in the README](../README.md) | Yes |
| Browse, read, and write features | [C feature access](#inspect-and-change-camera-features-in-c) | Yes |
| Set exposure and poll frames | [C++ acquisition](#configure-and-acquire-in-c) | Use a continuous-acquisition producer |
| Trigger each image in software | [CLI](#software-triggered-capture-with-the-cli) or [C](#software-triggered-capture-in-c) | Yes |
| Receive and release a single completion | [Finite wait in C](#wait-for-a-frame-in-c) | See the C software-trigger example |
| Wake the application on a frame | [Linux epoll and eventfd](#wait-for-frames-with-epoll) | Yes |
| Poll on an application timer | [GLib or libuv](#integrate-with-an-event-loop) | Yes |

## Inspect and change camera features in C

[features.c](features.c) opens the camera by serial number, borrows its remote node map, and queries the feature's type and access. It prints the current value, numeric limits or enumeration entries as applicable, and the readback after a write. It also shows how to apply an enumeration selector before inspecting or changing a dependent feature, and how to execute a command and query completion.

The register-backed test CTI exposes writable nodes with deterministic values. Use it to try these commands without a camera. It is built when `BUILD_TESTING=ON`.

```sh
cmake --build build --target iris-test-cti
export GENICAM_GENTL64_PATH="$PWD/build${GENICAM_GENTL64_PATH:+:$GENICAM_GENTL64_PATH}"
export IRIS_FAULT=example
features=build/examples/iris-example-features
"$features" iris-test-cti.cti test-serial browse Root
"$features" iris-test-cti.cti test-serial browse AcquisitionControl
"$features" iris-test-cti.cti test-serial get Width
"$features" iris-test-cti.cti test-serial set Width 48
"$features" iris-test-cti.cti test-serial set ExposureTime 450
"$features" iris-test-cti.cti test-serial set ReverseX 1
"$features" iris-test-cti.cti test-serial set DeviceUserID iris-demo
"$features" iris-test-cti.cti test-serial --select TriggerSelector FrameStart set TriggerMode On
"$features" iris-test-cti.cti test-serial execute TriggerSoftware
unset IRIS_FAULT
```

Each invocation opens a fresh fixture instance. In the selector example, the selector write and the dependent read/write/readback all happen in one session. On a real device, use features and values supported by its node map. The tool leaves any written values in effect and only issues a command when explicitly requested.

The fixture reports `TriggerSoftware pending` on the first completion query. For commands that need to finish before the next operation, continue calling `iris_feature_command_done` with an application deadline.

## Configure and acquire in C++

[configure_and_acquire.cpp](configure_and_acquire.cpp) opens a camera by serial number, checks `ExposureTime` type and access, reports its limits and units, writes the requested exposure, and reads it back. It sets and reads back `AcquisitionMode=Continuous`, starts the stream, then polls in batches of four. The callback sees the frame only while Iris lends it. The example stops and closes the stream, device, and context.

Pass the CTI path, the serial number, and the exposure in the unit reported
by the device. Use an idle device that supports continuous acquisition.

```sh
build/examples/iris-example-configure-and-acquire /path/to/producer.cti device-serial 2000
```

The program exits with an error if it cannot obtain eight complete frames
within five seconds.

## Software-triggered capture with the CLI

Build the in-tree mock CTI and CLI. The mock uses the GenTL header and needs
no camera SDK.

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --target iris-gentl iris-test-cti
IRIS_FAULT=progressive-trigger build/iris-gentl acquire 2 \
  --cti "$PWD/build/iris-test-cti.cti" --stream-only --buffers 1 \
  --set TriggerSelector=FrameStart --set TriggerMode=Off \
  --set TriggerSource=Software --set TriggerMode=On \
  --trigger TriggerSoftware
```

The CLI starts the host stream, issues `TriggerSoftware` before each wait,
and releases each completed frame. The mock returns two 2 × 4 Mono16
images, each 16 bytes. Add `--output frames.raw` to save them in a new file.

## Software-triggered capture in C

[software_trigger.c](software_trigger.c) uses `iris_feature_write_batch` to
apply the same settings and reads them back. It verifies that the stream
times out before the trigger, releases the completed frame, and waits for
another timeout to confirm exactly one completion. It then stops and
closes the stream, device, and context. [GenICam SFNC trigger controls](https://www.emva.org/wp-content/uploads/GenICam_SFNC_v2_8.pdf)

```sh
cmake --build build --target iris-example-software-trigger iris-test-cti
IRIS_FAULT=progressive-trigger \
  build/examples/iris-example-software-trigger "$PWD/build/iris-test-cti.cti"
ctest --test-dir build -R '^example-mock-software-trigger$' --output-on-failure
```

Set `IRIS_TRIGGER_CTI` to run the example with an external test producer.
See *Optional external simulators* in the [user guide](../docs/guide.md).

## Wait for a frame in C

On a capture thread, a finite wait lets the producer wake the thread when a
buffer completes. Call this function after `iris_stream_start`. It handles
one completion and returns the wait or release status.

```c
#include <iris.h>
#include <inttypes.h>
#include <stdio.h>

iris_status_t receive_one(iris_stream_t *stream)
{
    iris_frame_t frame = {0};
    iris_status_t status = iris_stream_wait_frame(stream, 250, &frame);
    if (status != IRIS_OK)
        return status;

    if (frame.status == IRIS_FRAME_COMPLETE) {
        printf("%" PRIu64 "x%" PRIu64 ", %zu bytes\n", frame.width, frame.height, frame.image_size);
        /* Read frame.data here while the buffer is borrowed. */
    }

    /* Every IRIS_OK wait needs a release, including rejected images. */
    return iris_stream_release_frame(stream, &frame);
}
```

Handle `IRIS_TIMEOUT` according to your application's deadline.
`IRIS_STOPPED` can end a capture thread after a stop request. If a valid
release reports a producer error, its borrow has been consumed. Stop the
stream to recover. The [C software-trigger example](software_trigger.c)
shows the surrounding setup and teardown.

## Wait for frames with epoll

[epoll_capture.c](epoll_capture.c) uses a blocking Iris reader and a queue of
four borrowed frames. When the queue fills, the reader waits for space before
dequeueing another frame from the Producer. The application owns both the queue
and the notification FD.

The reader signals the `eventfd` as soon as it adds a frame to an empty queue.
The loop processes up to four frames per turn. While the reader is running,
the loop clears the notification when it takes the last queued frame. Both
operations use the queue mutex so a new arrival can signal again after the
queue empties. The FD stays readable while frames remain or the reader has
exited.
Applications can use the same pattern with `poll`, level-triggered `epoll`, or a
level-triggered framework FD watcher.
[Linux eventfd](https://man7.org/linux/man-pages/man2/eventfd.2.html) ·
[Linux epoll](https://man7.org/linux/man-pages/man7/epoll.7.html)

The loop releases each frame after processing. At shutdown it wakes the
reader, stops the stream to cancel any outstanding Iris wait, joins the
reader, and releases any frames left in the queue. It can then close the
notification FD and the stream.

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --target iris-example-epoll iris-test-cti
IRIS_FAULT=progressive-pool \
  build/examples/iris-example-epoll "$PWD/build/iris-test-cti.cti" test-serial
ctest --test-dir build -R '^example-epoll$' --output-on-failure
```

The example prints each complete image's dimensions and byte count. It
returns success after eight complete images and reports a timeout if it
reaches its five-second deadline. For a camera configured for continuous
acquisition, pass its CTI and serial number.

## Integrate with an event loop

These programs use the same [Iris setup](capture.c) as the epoll example.
GLib and libuv call the same [polling code](event_loop.c).
Each timer tick polls for at most four completions and counts only complete
images. The program exits after eight complete images or a five-second
deadline. The [poll handler](event_loop.c) is where you can process an image
or copy it into application-owned storage.

Each example has a separate build option. To build just one, install its
development package and enable its option. On Debian or Ubuntu, the packages
are `pkg-config`, plus `libglib2.0-dev` for GLib or `libuv1-dev` for libuv.
To build both and run with the mock CTI, use these commands.

```sh
cmake -S . -B build -DBUILD_TESTING=ON -DIRIS_EXAMPLE_GLIB=ON -DIRIS_EXAMPLE_LIBUV=ON
cmake --build build --target iris-example-glib iris-example-libuv iris-test-cti
IRIS_FAULT=progressive-pool \
  build/examples/iris-example-glib "$PWD/build/iris-test-cti.cti" test-serial
IRIS_FAULT=progressive-pool \
  build/examples/iris-example-libuv "$PWD/build/iris-test-cti.cti" test-serial
```

Both commands print `Captured 8 complete frames`. To use a real camera,
pass its CTI and serial without `IRIS_FAULT`. Configure the camera for
continuous acquisition before running the example.

### GLib and GTK

[glib_capture.c](glib_capture.c) attaches a timeout source to the main loop's
context. In an existing application, attach the source to the context that
already drives your UI or I/O. Return `G_SOURCE_REMOVE` to remove the timer
from its callback, or call `g_source_destroy` on the loop thread during
shutdown. Keep the application's main loop running when only capture ends.
[GLib timeout source](https://docs.gtk.org/glib/func.timeout_source_new.html)

### libuv

[libuv_capture.c](libuv_capture.c) starts a repeating `uv_timer_t` on its loop.
If your application already owns a `uv_loop_t`, use that loop and close just
the timer when capture ends. Keep the timer storage alive until its close
callback runs. [libuv timers](https://docs.libuv.org/en/v1.x/timer.html) ·
[libuv handle lifetime](https://docs.libuv.org/en/v1.x/handle.html)

Both examples use a 5 ms interval to demonstrate scheduling. See
*Poll from an application event loop* in the [user guide](../docs/guide.md)
to choose a polling budget and handle buffer ownership in your application.
