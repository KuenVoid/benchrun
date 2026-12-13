# Architectural Rules

- Keep process lifecycle logic in [src/benchmark/runner.cpp](src/benchmark/runner.cpp)
  and expose only the execution boundary and result types through
  [src/benchmark/runner.h](src/benchmark/runner.h).
- Keep dataset path validation and directory enumeration in
  [src/benchmark/datasets.cpp](src/benchmark/datasets.cpp) so batch and
  interactive modes share the same ordering and hidden-entry rules.
- Keep CLI parsing and configuration validation behind
  [src/cli/cli.h](src/cli/cli.h);
  do not make other modules depend on parser implementation details.
- Keep statistical aggregation behind
  [src/benchmark/stats.h](src/benchmark/stats.h); it should consume run results and
  remain independent of process-launching and rendering code.
- Keep terminal, JSON, and CSV rendering behind
  [src/reporting/reporter.h](src/reporting/reporter.h). Split focused rendering helpers
  or modules if [src/reporting/reporter.cpp](src/reporting/reporter.cpp) grows
  substantially.
- Keep [src/app/main.cpp](src/app/main.cpp) as the CLI entry point and
  top-level orchestration layer: parse and validate configuration, execute the
  benchmark, aggregate results, render the report, and return the appropriate
  status. Route presentation through the CLI and reporting modules rather than
  adding user-facing output to the runner or statistics modules.
- Keep the interactive full-screen and command-prompt interface in
  [src/cli/interactive_cli.cpp](src/cli/interactive_cli.cpp), invoked from
  the entry point only when `--cli` is supplied by itself.
- Preserve the existing result model: command outcomes belong in
  `RunResult`, while preparation or execution infrastructure failures belong
  in `RunnerError`.
- Keep platform-specific process and resource-limit behavior in the runner;
  expose normalized, stable result values to statistics and reporting.
- Use C++ unit tests to complement the shell smoke suite. Do not add
  repository-specific executables to the default test path.

## Source layout

```text
src/
├── app/        # Process entry point and top-level orchestration
├── cli/        # Option parsing and interactive terminal interface
├── benchmark/  # Process runner and timing statistics
└── reporting/  # Terminal and machine-readable output formats
tests/          # Unit and end-to-end CLI tests
```

The `benchrun` and `benchrun_unit_tests` targets in `CMakeLists.txt` compile
application, CLI, benchmark, and reporting code from their corresponding
directories. Add new source files to the appropriate CMake target and keep
tests pointed at the public module headers.
