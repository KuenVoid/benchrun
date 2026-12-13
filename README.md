# benchrun

[![CI](https://github.com/KuenVoid/benchrun/actions/workflows/ci.yml/badge.svg)](https://github.com/KuenVoid/benchrun/actions)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-blue.svg)](https://isocpp.org/)

benchrun is a lightweight C++20 command-line benchmark runner for Linux and
macOS. It supports repeated executions, warmups, adaptive run counts,
resource limits, execution environment controls, and terminal or
machine-readable reports.

## Quick start

```bash
# Run a command once
benchrun ./my_program arg1 arg2

# Run 10 measured times with 2 warmups
benchrun -n 10 -w 2 ./my_sort 100000

# Limit execution time and virtual memory
benchrun -t 2000 -m 256 -- ./my_program
```

Use `--` before the benchmarked command when it has options that might be
mistaken for benchrun options:

```bash
benchrun -n 5 -- ./my_app -n 100 -q
```

## Features

- Multiple measured runs and warmups
- Minimum, maximum, and target-time adaptive run counts
- Optional stopping when timings stabilize
- Wall time, user CPU time, system CPU time, and peak RSS statistics
- Per-run timeout and virtual-address-space limits
- Quiet mode and shell command execution
- Working directory, environment, and stdin controls
- File and directory datasets, including per-dataset time-complexity comparisons
- Terminal, JSON, and CSV output
- No runtime dependencies beyond a C++20 toolchain and POSIX APIs

## Demo

```bash
benchrun -n 10 -w 2 -t 2000 -m 256 -- ./my_algo < input.txt
```

Example output:

<img width="592" height="135" alt="benchrun terminal summary" src="https://github.com/user-attachments/assets/6b0ada1d-1b6b-4493-b6f8-9edc3216256c" />

## Usage

### Interactive terminal interface

Start the full-screen interface without other options:

```bash
benchrun --cli
```

Use the arrow keys or `h`, `j`, `k`, and `l` to move through the fixed-width
menu, then press Enter. Configure a program, datasets, run counts, adaptive
mode, time-comparison mode, and output format there. The interface returns to
the menu after each benchmark, so you can change the program and run again
without restarting benchrun.

Press `i` for the command prompt. Common commands include `program`,
`runs`, `warmup`, `dataset`, `run`, `show`, `back`, and `quit`. Use
`set <setting> <value>` for the full benchmark configuration:

```text
benchrun> program ./my_program --mode quick
benchrun> runs 3
benchrun> warmup 1
benchrun> dataset ./inputs
benchrun> set time-com on
benchrun> run
benchrun> program ./another_program
benchrun> run
```

For a time-comparison CSV, set a dataset path, enable `time-com`, and run.
This writes `report.csv`, one column per selected dataset. Warmups and child
output are omitted, and the interactive session remains available after the
report is written.

Settings include all normal benchmark controls: `min-runs`, `max-runs`,
`target-time`/`duration`, `auto-stop`, `tolerance`, `stable-count`, `timeout`,
`max-mem`, `cwd`, repeatable `env`, `clear-env`, `stdin-file`, `null-stdin`,
`quiet`, and `verbose`. `set output` accepts `terminal`, `json`, `runs-json`,
or `csv`. Boolean settings accept `on` or `off`.

Use `clear <setting>` to reset a single setting, for example `clear dataset`,
`clear timeout`, or `clear output`. Setting names are the same names listed in
`help`; `dataset`/`data-set` and `target-time`/`duration` are aliases.
`clear env` removes configured environment assignments, while
`clear clear-env` stops benchrun from clearing the inherited environment.
`clear adaptive` resets the adaptive run controls together.
`clear --all` resets the target program and every interactive setting to
defaults. `show` displays the current configuration; `help` describes setting
values and reset names.

In the full-screen menu, press Backspace to reset the currently highlighted
setting or category. For example, it clears the program, dataset, run count,
warmups, time-com mode, adaptive settings, advanced settings, or output format
depending on the selection. Press uppercase `R` to reset the program and all
interactive settings at once. The Run and Exit menu items have nothing to
reset.

The program command is interpreted as shell syntax so commands with arguments
can be entered as one value. Quote paths and shell arguments as needed.
Adaptive settings and fixed `runs` are mutually exclusive, matching regular
benchrun mode.

The interface requires an interactive terminal. `--cli` is a standalone
option and cannot be combined with regular benchmark flags or a target command.

### Basic benchmarking

```bash
# Mute output from the benchmarked program
benchrun -n 10 -w 2 -q ./my_sort 100000

# Run verbose warmup and measured-run results
benchrun --verbose -n 5 -- ./my_app
```

### Adaptive repetition

Adaptive mode starts when `--min-runs`, `--max-runs`, `--target-time`,
`--duration`, or `--auto-stop` is supplied. It cannot be combined with
`-n`, `-r`, or `--runs`.

```bash
# Measure at least 5 times and stop after 2 seconds of measured wall time
benchrun --min-runs 5 --target-time 2000 --max-runs 50 ./my_sort 100000

# Stop when timings stabilize
benchrun --auto-stop --tolerance 1 --stable-count 5 ./my_sort 100000
```

Benchrun always performs warmups first; warmups do not count toward measured
run totals or adaptive thresholds.

- `--min-runs` sets the measured-run floor.
- `--target-time` and `--duration` set an accumulated measured-wall-time goal.
- `--max-runs` sets a hard measured-run cap.
- `--auto-stop` compares timings with recent successful measurements and can
  stop a benchmark when it stabilizes.

`--auto-stop` uses a default hard cap of 500 measured runs. Supply
`--max-runs` to replace that cap. When `--target-time` is also set, both the
target-time and stability conditions must be met after the minimum-run floor.

Stability compares each eligible run with the median of the five immediately
preceding successful measured runs. The current run is excluded from its
comparison window. The absolute difference must be within `--tolerance`
(default: 100 ms) for `--stable-count` consecutive comparisons (default: 5).
The first comparison therefore requires six successful runs. A failed or
timed-out run clears the comparison window and resets the stable count.

Without `--auto-stop`, adaptive mode stops once the minimum run count and
target-time condition are met, or at `--max-runs` when that cap is reached.
For example, `--min-runs 5 --max-runs 20` runs five times unless another
condition intervenes.

### Dataset benchmarking and time-complexity CSV

Use `--data-set <path>` to pass dataset paths to the benchmarked program as
arguments after its existing arguments:

```bash
# Pass one input file as one additional argument
benchrun --data-set ./inputs/small.txt -- ./my_sort

# Pass every visible entry in the directory together on each invocation
benchrun --data-set ./inputs -n 5 -- ./my_sort

# Compare each dataset separately and write its timings to report.csv
benchrun --data-set ./inputs --time-com --runs 3 -- ./my_sort
```

When `--data-set` names a file, that file is one dataset. When it names a
directory, benchrun selects its immediate non-hidden entries, ordered by
filename, and passes their paths together as arguments on each run. Entries
whose names begin with `.` are excluded. Enumeration is not recursive; a
visible subdirectory is itself passed as one entry. A directory with no
visible entries is an error.

`--time-com` requires `--data-set`. It runs the target separately for each
selected dataset, appending one dataset path per invocation. A file path
selects one dataset; a directory selects one dataset for each visible
immediate entry. The CSV is written to `report.csv` in the directory where
benchrun is invoked. It has one column per dataset, labeled with the dataset
filename, and one row per measured round containing wall-clock milliseconds.
Warmups are excluded. No terminal report or child output is printed in this
mode. If adaptive settings stop at different run counts for different
datasets, rows are aligned by run index and remaining cells are empty. The
file is replaced on each run.

`--runs`, warmups, and adaptive flags keep their existing meanings and are
applied independently to each dataset in time-complexity mode. Fixed run
counts cannot be combined with adaptive flags, as in ordinary benchmarks.
Timeout, memory, working-directory, environment, stdin, and shell settings
also continue to apply to every target invocation. `--time-com` cannot be
combined with `--json`, `--runs-json`, `--csv`, or `--verbose`; it always
writes its dataset-comparison CSV.

### Resource and execution controls

```bash
# Kill the child after 2 seconds
benchrun -t 2000 -- ./my_program

# Limit virtual address space to 256 MB
benchrun -m 256 -- ./my_program

# Run raw shell syntax
benchrun --shell -- printf 'hello\n' '|' wc -c
```

Shell mode passes the command arguments as raw `/bin/sh -c` syntax. It does
not quote or escape individual arguments, so quote the command as needed by
your shell and use argv mode when arguments must remain literal.

### Execution environment

```bash
# Set the working directory
benchrun --cwd /tmp -- ./my_app

# Set environment variables
benchrun --env MODE=test --env REGION=local -- ./my_app

# Start with a minimal environment
benchrun --clear-env --env MODE=test -- ./my_app

# Read stdin from a file
benchrun --stdin-file fixture-input.txt -- ./my_app

# Discard stdin
benchrun --null-stdin -- ./my_app
```

`--stdin-file` and `--null-stdin` cannot be used together. These controls can
also be combined:

```bash
benchrun --cwd /tmp --clear-env --env MODE=test \
  --null-stdin -- ./my_app
```

Each measured run starts its own process group. Timeout cleanup includes
descendants.

### Machine-readable output

```bash
benchrun --json -n 5 -- ./my_app
benchrun --runs-json -- ./my_app
benchrun --csv -n 5 -- ./my_app
```

Machine-readable modes write files in the directory where benchrun is invoked:

- `--json` writes the aggregate report and per-run records to `report.json`.
- `--runs-json` writes only schema-versioned per-run records to `report.json`.
- `--csv` writes measured-run records to `report.csv`.

Running `--json` or `--runs-json` replaces an existing `report.json`. Running
`--csv` replaces an existing `report.csv`. These modes print a file-written
confirmation instead of the machine-readable report itself.

### CLI options

| Flag | Default | Description |
|---|---|---|
| `-n, -r, --runs <int>` | `1` | Number of measured executions |
| `-w, --warmup <int>` | `0` | Unmeasured warmup executions |
| `--min-runs <int>` | `1` | Minimum measured runs in adaptive mode |
| `--max-runs <int>` | unlimited | Maximum measured runs in adaptive mode |
| `--target-time <ms>` | `0` (off) | Required accumulated measured wall time |
| `--duration <ms>` | `0` (off) | Alias for `--target-time` |
| `--auto-stop` | `false` | Stop when measured timings stabilize |
| `--tolerance <ms>` | `100` | Maximum stable timing difference |
| `--stable-count <runs>` | `5` | Consecutive comparisons required for stability |
| `-q, --quiet` | `false` | Redirect child stdout and stderr to `/dev/null` |
| `-s, --shell` | `false` | Execute the command through `/bin/sh -c` |
| `-t, --timeout <ms>` | `0` (off) | Kill the child after the timeout |
| `-m, --max-mem <MB>` | `0` (off) | Limit virtual address space with `RLIMIT_AS` |
| `--json` | `false` | Write aggregate and per-run JSON results |
| `--runs-json` | `false` | Write per-run JSON records |
| `--csv` | `false` | Write measured per-run CSV records |
| `--data-set <path>` | | Pass one file or a directory's visible entries as target arguments |
| `--time-com` | `false` | Run datasets separately and write comparison timings to `report.csv` |
| `--cli` | `false` | Open the standalone interactive terminal interface |
| `--verbose` | `false` | Print individual warmup and measured-run results |
| `--cwd <path>` | inherited | Set the child working directory |
| `--env <KEY=VALUE>` | inherited | Set a child environment variable; repeatable |
| `--clear-env` | `false` | Clear inherited environment variables |
| `--stdin-file <path>` | inherited | Read child stdin from a file |
| `--null-stdin` | `false` | Connect child stdin to `/dev/null` |
| `-h, --help` | | Display usage information |

Run `benchrun --help` for the version included with your build.

## Build and install

benchrun requires a C++20 compiler and CMake 3.20 or newer on Linux or macOS.

### CMake

Configure, build, and run all tests with this single paste-ready command:

```bash
cmake -S . -B build && cmake --build build --parallel && ctest --test-dir build --output-on-failure
```

The `&&` operators ensure each step starts only if the previous one succeeds.
For the individual steps:

```bash
cmake -S . -B build
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

To install the executable into `~/.local/bin`:

```bash
mkdir -p ~/.local/bin
cp build/benchrun ~/.local/bin/benchrun
```

Add the directory to `PATH` if necessary:

```bash
export PATH="$HOME/.local/bin:$PATH"
```

For persistent configuration, add that line to `~/.bashrc` or `~/.zshrc`.

### Direct compiler build

```bash
g++ -std=c++20 -Wall -Wextra -Wpedantic \
  -Isrc/cli -Isrc/benchmark -Isrc/reporting \
  src/app/main.cpp src/cli/cli.cpp src/cli/interactive_cli.cpp \
  src/benchmark/datasets.cpp src/benchmark/runner.cpp \
  src/benchmark/stats.cpp src/reporting/reporter.cpp \
  -o benchrun

./benchrun --help
tests/smoke.sh ./benchrun
```

Clang is also supported:

```bash
clang++ -std=c++20 -Wall -Wextra -Wpedantic \
  -Isrc/cli -Isrc/benchmark -Isrc/reporting \
  src/app/main.cpp src/cli/cli.cpp src/cli/interactive_cli.cpp \
  src/benchmark/datasets.cpp src/benchmark/runner.cpp \
  src/benchmark/stats.cpp src/reporting/reporter.cpp \
  -o benchrun
```

### Sanitizer build

```bash
cmake -S . -B build-sanitize -DBENCHRUN_ENABLE_SANITIZERS=ON
cmake --build build-sanitize --parallel
ctest --test-dir build-sanitize --output-on-failure
```

## Testing

The test suite includes C++ unit tests and a dependency-light shell smoke
suite.

```bash
cmake -S . -B build
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The smoke suite exercises CLI flags, output formats, execution controls,
failure outcomes, timeout cleanup, and JSON/CSV field structure. It uses the
system shell and standard POSIX utilities.

For a direct build, run:

```bash
tests/smoke.sh ./benchrun
```

## Statistics

Timing statistics include successful measured runs only. Warmups and failed,
signaled, or timed-out executions are excluded.

| Metric | Meaning |
|---|---|
| Wall | Real elapsed time from before the child is waited on until it is reaped |
| User | CPU time spent by the child in user mode |
| Sys | CPU time spent by the child in kernel mode |
| Peak RSS | Maximum resident memory used by the child |

Wall time is measured from before the child is waited on until `wait4` reaps
it. User and system CPU time come from `wait4` resource usage. Wall time can
differ from `User + Sys` because it includes scheduler delays, I/O, locks, and
other system activity.

Peak RSS is read from `ru_maxrss` and normalized to bytes. Linux reports this
value in kilobytes; macOS reports bytes.

For each metric, benchrun reports:

- **Mean**: arithmetic average
- **Stddev**: sample standard deviation
- **Median**: middle value, or the average of the two middle values for an
  even-sized sample
- **Min**: smallest value
- **Max**: largest value

A one-run sample has a standard deviation of `0`.

## Architecture

The implementation is divided into focused modules:

```text
src/
├── app/
│   └── main.cpp                 # Process entry point and orchestration
├── cli/
│   ├── cli.h / cli.cpp          # Option parsing and validation
│   └── interactive_cli.h / .cpp # Persistent interactive interface
├── benchmark/
│   ├── datasets.h / .cpp        # Dataset path resolution
│   ├── runner.h / .cpp          # Process execution and resource controls
│   └── stats.h / .cpp           # Result aggregation
└── reporting/
    └── reporter.h / .cpp        # Terminal, JSON, and CSV output
tests/
├── unit_tests.cpp       # C++ unit tests
└── smoke.sh             # End-to-end CLI smoke suite
```

See [ARCHITECTURE.md](ARCHITECTURE.md) for module boundaries and
[CONTRIBUTING.md](CONTRIBUTING.md) for development guidance.
