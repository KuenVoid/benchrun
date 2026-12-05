# Contributing

Contributions to benchrun are welcome. Students and C++ enthusiasts can get
started with the [good first issues](https://github.com/KuenVoid/benchrun/issues?q=is%3Aissue+is%3Aopen+label%3A%22good+first+issue%22)
or by reviewing the [architectural rules](ARCHITECTURE.md).

## Development setup

Benchrun requires a C++20 compiler and CMake 3.20 or newer. Configure, build,
and run the unit and smoke tests with:

```bash
cmake -S . -B build
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Keep application source files in `src/` and tests in `tests/`. Preserve the
module boundaries documented in [ARCHITECTURE.md](ARCHITECTURE.md), and add
tests for behavior changes.

## Pull requests

- Keep changes focused and explain the user-visible or internal behavior they
  affect.
- Run the relevant tests before opening a pull request.
- Include a concise summary and testing details in the pull request description.
