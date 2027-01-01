# Build, install and test

Use a little-endian macOS or Linux host, a C++20 compiler, CMake 3.20+
and Python 3.10+. The command line uses POSIX file I/O. Swift 6 is
optional. Run commands at the project root.

## Inspect without tables

The library, command line and parser tests build offline. No media,
publications or generated files are needed for this step.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 4
ctest --test-dir build --output-on-failure
build/ac4 --help
```

The default suite includes playback, rendering, CLI controls and exact seeks.
`tests/offline_player.py` builds a private fixed-width test alphabet, a
synthetic filter and matching signals in `build/offline-player/.build`.
These data cannot decode real recordings. Never install them, pass them
to a player for other media or mix them with the ETSI data.

Run the Swift worker tests with the same fixtures after CTest.

```sh
STAGEWEFT_FIXTURES="$PWD/build/offline-player/.build" swift test -j 4
```

Use `-DBUILD_TESTING=OFF` to omit the tests and the Python build dependency.

## Generate the numeric data

Decoding needs codebooks, frequency boundaries, filters and rendering
data. Install Poppler's `pdftotext` and put it on PATH. Choose one source.

```sh
python3 tools/books.py --fetch
```

Or point the same program at an existing directory of unmodified publications.

```sh
python3 tools/books.py --offline /path/to/publications
```

| ETSI edition | PDF | Numeric attachment |
|---|---|---|
| TS 103 190-1 V1.4.1 | `ts_10319001v010401p.pdf` | `ts_10319001v010401p0.zip` |
| TS 103 190-2 V1.3.1 | `ts_10319002v010301p.pdf` | `ts_10319002v010301p0.zip` |

[books.py](../tools/books.py) pins SHA-256 for each file and both ZIP
members. It reads numeric initializers as data, checks dimensions and
extracts missing parameters from specific PDF pages. It never runs or
compiles the attachments. A digest or layout error stops generation.
Check the edition, filenames and Poppler installation before investigating
the extraction rules. Do not relax the pins to accommodate an error page.

The default output is `.build/`. Change it with `--output DIR`. The
command line looks for `--tables DIR`, then `AC4_TABLES`, then `.build`
relative to the working directory. C and Swift callers supply a directory
explicitly. Use a private directory you control. The build and install
targets do not download or redistribute tables.

## Install

```sh
cmake -S . -B build -DCMAKE_INSTALL_PREFIX="$PWD/local"
cmake --build build -j 4
cmake --install build
export PATH="$PWD/local/bin:$PATH"
export AC4_TABLES="$PWD/.build"
export PKG_CONFIG_PATH="$PWD/local/lib/pkgconfig:$PWD/local/lib64/pkgconfig"
cc -std=c11 examples/blocks.c $(pkg-config --cflags --libs --static ac4) -o build/blocks
build/blocks "$AC4_TABLES" programme.ac4
```

Use the same prefix at configuration and installation so the paths in
`ac4.pc` match the installation. The static archive needs the platform
C++ runtime. For CMake consumers set `CMAKE_PREFIX_PATH` to the prefix
and enable both C and C++ in the consuming project.

```cmake
cmake_minimum_required(VERSION 3.20)
project(reader LANGUAGES C CXX)
find_package(ac4 CONFIG REQUIRED)
add_executable(reader blocks.c)
target_link_libraries(reader PRIVATE ac4::ac4)
```

The [C header](../include/vespertine_ac4.h) is the installed API.
Swift Package Manager builds the same sources directly. Depend on the
`Stageweft` product for the wrapper or `CAC4` to import the C interface.
The older `VespertineAC4` Swift product re-exports the same decoder types.

## Test the signal path

After generating the data, pass its absolute directory at configure time.
CMake copies the data into the build tree. CTest writes synthetic streams
there, including deliberate syntax errors and known signals.

```sh
cmake -S . -B build -DAC4_TABLES="$PWD/.build" -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 4
ctest --test-dir build --output-on-failure
export AC4_FIXTURES="$PWD/build/.build"
for source in etsi offline; do
  STAGEWEFT_FIXTURES="$PWD/build/$source-player/.build" \
    swift test -j 4 --scratch-path build/swift --disable-build-manifest-caching
done
```

The two player directories use the same [signal writer](../spectral-tests/player_signals.py).
Each stream is encoded with the tables beside it. The `etsi-player` tests
exercise the published codebooks and filters. The `offline-player` tests
use the private test alphabet. Both check the same playback controls,
reader behaviour and speaker assignments.

The Swift tests also run without fixtures, skipping fixture-dependent tests.
The full suite covers spectra, synthesis, speaker routing, approximate
and exact seeks, WAV order and bounded decoder mutations.

### With local recordings

Set `-DAC4_TEST_DIR=/absolute/path` or export `AC4_TEST_DIR` before
configuring a fresh build. Use a dedicated directory. CTest recursively
inspects regular AC-4, MP4, M4A and TS inputs, including candidate PIDs.
Add `verify.json` in that directory to request complete per-selection
checks. For instance, these two entries select different output paths.

```json
[
  {"file":"programme.mp4","options":["--index","1"]},
  {"file":"capture.ts","options":["--pid","4009","--edges","--layout","7.1.4"]}
]
```

Set `AC4_TABLES` in the CTest environment or configure the data directory
as above to run verification. For the separate digest comparison, see
[measurements](measurements.md).

### Sanitizers and fuzzing

```sh
CC=clang CXX=clang++ cmake -S . -B build-san -DAC4_SANITIZE=ON \
  -DCMAKE_CXX_FLAGS=-O1 -DAC4_TABLES="$PWD/.build"
cmake --build build-san -j 4
ctest --test-dir build-san --output-on-failure
```

Omit the table argument for the offline core suite. For sustained fuzzing
use a Clang distribution with the libFuzzer runtime. Keep instrumented
binaries separate from release builds.

```sh
CC=clang CXX=clang++ cmake -S . -B build-fuzz -DAC4_FUZZ=ON -DAC4_SANITIZE=ON
cmake --build build-fuzz -j 4
build-fuzz/fuzz-containers -runs=2000 -max_len=4096 -rss_limit_mb=1024
mkdir -p build-fuzz/seeds
cp build/.build/seek-3 build/.build/object-options-0 build-fuzz/seeds/
AC4_TABLES="$PWD/.build" build-fuzz/fuzz-decoder build-fuzz/seeds -runs=500 -rss_limit_mb=1024
```

The decoder driver treats missing tables as a setup failure. Ordinary
CI runs offline tests on Linux and macOS. A separate manual workflow
retrieves the pinned publications, runs the synthesis suite and tests
Swift with both sets of generated signals.
