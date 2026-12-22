## Running Tests (with `check` target)

All tests are wired to the `check` target, which builds the test binaries and runs CTest in one command.

### 1. Configure

```bash
cmake -S . -B build-release
```

### 2. Build and run all tests

```bash
cmake --build build-release --target check --parallel
```

This builds the test executables and runs `ctest --output-on-failure`:

- `megatoy_tests`: everything below `src/app`.
- `megatoy_gui_tests`: `tests/app` and `tests/gui`, with stand-ins for the
  system's Trash, dialogs and browser.
- `folder_watcher_test`

A new `*_test.cpp` under `tests` is picked up by the next build.

### Running some of the tests

The tests use [doctest](https://github.com/doctest/doctest):

```bash
build-release/megatoy_tests -ltc                  # list
build-release/megatoy_tests -sf="*patch_write*"   # one file
build-release/megatoy_tests -tc="*sort*"          # by name
```

After a change that is meant to be heard, write a new reference for
`tests/audio/sound_reference_test.cpp`:

```bash
build-release/megatoy_tests -tc="write a new sound reference" --no-skip
```

For Clang line coverage, configure with `-DMEGATOY_COVERAGE=ON`, build,
then run `python3 tools/coverage.py build-cov`. The script runs CTest.

### Comparing what two commits draw

```bash
CMAKE_BUILD_PARALLEL_LEVEL=8 \
  python3 tests/tools/drawing/compare.py main HEAD build-release
```

builds `ui_drawing` at both commits, which uses the app's windows by a script
without showing them, and lists the steps and windows that are drawn
differently. The dependencies come from the build folder named last. Each
commit plays its own script, so change the script in a commit of its own. For
changes not committed yet, give `$(git stash create)` in place of `HEAD`.
