# Iris GenTL

[![CI](https://github.com/DarrylGamroth/iris-gentl/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/DarrylGamroth/iris-gentl/actions/workflows/ci.yml)
[![Codecov](https://codecov.io/gh/DarrylGamroth/iris-gentl/branch/main/graph/badge.svg)](https://codecov.io/gh/DarrylGamroth/iris-gentl)

Iris GenTL is a C library for discovering cameras, configuring GenApi features,
and acquiring frames on Linux x86-64. One process can use multiple GenTL
Producers (`.cti` files).

| To | Start here |
| --- | --- |
| Try capture without a camera | [Quick start](#quick-start) |
| Install a release package | [Binary packages](#binary-packages) |
| Discover, configure, and capture from a camera | [User guide](docs/guide.md) |
| Use Iris from C or C++ | [Examples](examples/README.md) · `iris.h` |
| Integrate with an existing event loop | [epoll, GLib, and libuv examples](examples/README.md) |

## Quick start

Follow [Build and test](#build-and-test) to build Iris and the in-tree mock
producer. Run these commands from the repository root.

```sh
IRIS_FAULT=progressive-pool build/iris-gentl info --cti "$PWD/build/iris-test-cti.cti"
IRIS_FAULT=progressive-pool build/iris-gentl acquire 3 \
  --cti "$PWD/build/iris-test-cti.cti" --serial test-serial --timeout 1000
```

The second command prints the dimensions, format, and byte count for three
mock images. To use a camera, open its producer's CTI with the serial from
`info`. Capture uses the camera's current settings.

## Binary packages

Download the package for your Linux x86-64 distribution and verify it against
the release's `SHA256SUMS`. [GitHub releases](https://github.com/DarrylGamroth/iris-gentl/releases)

| Platform | Artifact | Install |
| --- | --- | --- |
| Debian 13 amd64 | `*_debian13_amd64.deb` | `sudo apt install ./iris-gentl_VERSION_debian13_amd64.deb` |
| Ubuntu 24.10 amd64 | `*_ubuntu24.10_amd64.deb` | `sudo apt install ./iris-gentl_VERSION_ubuntu24.10_amd64.deb` |
| CentOS 7.9 x86-64 | `*-centos7.9-x86_64.tar.gz` | Extract into a directory of your choice. Run `bin/iris-capture` from the extracted prefix. |

The v0.2.5 packages include `libiris`, `iris.h`, `iris-capture`, `iris-gentl`,
and EMVA's unmodified GenApi runtime with its notices. The Debian and Ubuntu packages use GenApi
3.5.1. The CentOS tarball uses GenApi 3.5.0 for glibc 2.17 and requires the
CentOS `libarchive`, `libxml2`, and `libstdc++` runtime packages. Supply the
GenTL Producer CTI and driver dependencies for your camera separately.

When linking a client against the tarball on CentOS 7.9, give the system linker
`-Wl,-rpath-link,/path/to/iris/lib/iris-gentl/genapi` so it can resolve the
bundled libraries. Set the client's loader path to find `libiris` in the
extracted prefix.

## Build and test

Iris currently targets Linux x86-64 with glibc. Building from source requires
C and C++17 compilers, CMake 3.18 or newer, and the libxml2 and libarchive
development packages (`libxml2-dev` and `libarchive-dev` on Debian and Ubuntu).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Building Iris uses the GenApi SDK headers, the GenApi runtime libraries, and the GenTL 1.6 reference header. CMake uses existing copies when it finds them. Otherwise it downloads GenApi 3.5.1 and GenTL 1.6 as needed, verifies their SHA-256 checksums, and caches them under `build/_deps/emva`. [EMVA downloads archive](https://www.emva.org/standards-technology/genicam/genicam-downloads-archive/)

For an offline build, set `GENICAM_ROOT` to an unpacked SDK and runtime, then configure with `-DIRIS_DOWNLOAD_EMVA=OFF -DGENTL_INCLUDE_DIR=/path/to/gentl`.

GitHub Actions runs the in-tree mock CTI suite, including concurrent capture and
sanitizer checks. Codecov reports line coverage for the consumer and CLI. See
*Contributor validation* in the [user guide](docs/guide.md) for local checks.

## Install and use

```sh
cmake --install build --prefix /path/to/iris
```

Applications that link to a prebuilt Iris library use `iris.h`. A default
source install needs the Iris library and GenApi runtime on the loader's
search path. The downloaded runtime is in
`build/_deps/emva/genapi-3.5.1/bin/Linux64_x64`. The release packages use
`-DIRIS_BUNDLE_GENAPI=ON` to install GenApi beside Iris with a relative loader
path. The [user guide](docs/guide.md) lists the environment settings.

Use `iris-gentl` to discover cameras, inspect GenApi features, and capture
frames. Set `GENICAM_GENTL64_PATH` to the directories containing your CTIs
or pass an absolute CTI path.

```sh
export GENICAM_GENTL64_PATH="/path/to/producers${GENICAM_GENTL64_PATH:+:$GENICAM_GENTL64_PATH}"
build/iris-gentl info
build/iris-gentl features --cti producer.cti 'Trigger*'
build/iris-gentl acquire --cti producer.cti --serial CAMERA_SERIAL
```

The [user guide](docs/guide.md) shows how to use the CLI for feature configuration,
snapshot comparison, event decoding, raw frame output, and capture diagnostics.

## Documentation

The C API reference is in `inc/iris.h`. Run `doxygen docs/Doxyfile` to generate
the HTML reference under `build-docs/html`.

Iris lends image buffers through nonblocking polls or a finite wait. It
supports caller-owned buffers, chunk data, multipart and GenDC payloads,
and progressive row capture on supporting producers. See *Acquire frames*
in the [user guide](docs/guide.md) for the receive and ownership rules.

The C API and ABI are provisional. Use the header that matches `libiris` and
rebuild clients when updating Iris.

## License

Iris is available under the [MIT License](./LICENSE). EMVA's GenApi SDK, runtime, and GenTL reference header are separately licensed. [EMVA GenICam license](https://www.emva.org/wp-content/uploads/GenICam_License_20231009.pdf)
