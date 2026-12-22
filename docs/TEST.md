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

- `megatoy_tests`: everything that needs no GUI.
- `megatoy_gui_tests`: `tests/gui`.
- `folder_watcher_test`

A new `*_test.cpp` under `tests` is picked up by the next build.

### Running some of the tests

The tests use [doctest](https://github.com/doctest/doctest):

```bash
build-release/megatoy_tests -ltc                  # list
build-release/megatoy_tests -sf="*patch_write*"   # one file
build-release/megatoy_tests -tc="*sort*"          # by name
```

For Clang line coverage, configure with `-DMEGATOY_COVERAGE=ON`, build,
then run `python3 tools/coverage.py build-cov`. The script runs CTest.
