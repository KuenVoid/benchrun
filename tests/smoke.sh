#!/bin/sh
set -eu

benchrun=${1:?usage: smoke.sh BENCHRUN}
# Resolve the executable before any test changes directory.
benchrun_dir=$(CDPATH= cd -- "$(dirname "$benchrun")" && pwd)
benchrun="$benchrun_dir/$(basename "$benchrun")"
tmp_dir=$(mktemp -d "${TMPDIR:-/tmp}/benchrun-smoke.XXXXXX")
trap 'rm -rf "$tmp_dir"' EXIT

"$benchrun" --help >"$tmp_dir/help"
grep -q "Usage:" "$tmp_dir/help"
grep -q -- "--auto-stop" "$tmp_dir/help"
grep -q -- "--data-set" "$tmp_dir/help"
grep -q -- "--time-com" "$tmp_dir/help"
grep -q -- "--cli" "$tmp_dir/help"

if "$benchrun" --cli --runs 2 >"$tmp_dir/cli-with-flags" 2>&1; then
    echo "--cli unexpectedly accepted regular benchmark flags" >&2
    exit 1
fi
grep -q -- "--cli cannot be combined" "$tmp_dir/cli-with-flags"

if "$benchrun" --cli >"$tmp_dir/cli-without-tty" 2>&1; then
    echo "--cli unexpectedly started without an interactive terminal" >&2
    exit 1
fi
grep -q -- "--cli requires an interactive terminal" "$tmp_dir/cli-without-tty"

"$benchrun" -h >"$tmp_dir/help-short"
grep -q "Usage:" "$tmp_dir/help-short"

if "$benchrun" >"$tmp_dir/missing" 2>&1; then
    echo "missing command unexpectedly succeeded" >&2
    exit 1
fi
grep -q "missing command" "$tmp_dir/missing"

"$benchrun" -n 2 -- /bin/echo success >"$tmp_dir/arg-mode"
grep -q "2/2 succeeded" "$tmp_dir/arg-mode"
grep -q "Total time:" "$tmp_dir/arg-mode"

"$benchrun" -r 2 -- /bin/echo success >"$tmp_dir/runs-short"
grep -q "2/2 succeeded" "$tmp_dir/runs-short"

"$benchrun" --runs 2 -- /bin/echo success >"$tmp_dir/runs-long"
grep -q "2/2 succeeded" "$tmp_dir/runs-long"

"$benchrun" --warmup 1 --runs 2 -- /bin/echo success >"$tmp_dir/warmup-runs-long"
grep -q "2/2 succeeded" "$tmp_dir/warmup-runs-long"
grep -q "(2 runs, 1 warmup)" "$tmp_dir/warmup-runs-long"

"$benchrun" --min-runs 2 --max-runs 2 --target-time 1000 -- /bin/echo adaptive-min-max \
    >"$tmp_dir/adaptive-min-max"
grep -q "2 measured runs" "$tmp_dir/adaptive-min-max"
grep -q "2/2 succeeded" "$tmp_dir/adaptive-min-max"

"$benchrun" --min-runs 2 --target-time 0 -- /bin/echo adaptive-min \
    >"$tmp_dir/adaptive-min"
grep -q "2 measured runs" "$tmp_dir/adaptive-min"

"$benchrun" --max-runs 3 -- /bin/echo adaptive-max \
    >"$tmp_dir/adaptive-max"
grep -q "3 measured runs" "$tmp_dir/adaptive-max"

"$benchrun" --auto-stop --tolerance 1000000000 --stable-count 1 \
    --max-runs 10 -- /usr/bin/true >"$tmp_dir/auto-stop-summary"
grep -q '^Stablized time:' "$tmp_dir/auto-stop-summary"
awk '/^Total time:/ { total = NR } /^Stablized time:/ { stabilized = NR }
    END { exit !(total > 0 && stabilized > total) }' "$tmp_dir/auto-stop-summary"

(cd "$tmp_dir" && "$benchrun" --auto-stop --tolerance 1000000000 \
    --stable-count 1 --max-runs 10 --json -- /usr/bin/true) >"$tmp_dir/auto-stop-json-terminal"
grep -Eq '"status":\{"total":([6-9]|10),' "$tmp_dir/report.json"
grep -q '"auto_stop":true' "$tmp_dir/report.json"
grep -Eq '([6-9]|10) measured runs' "$tmp_dir/auto-stop-json-terminal"

(cd "$tmp_dir" && "$benchrun" --auto-stop --tolerance 1000000000 \
    --stable-count 1 --max-runs 10 --runs-json -- /usr/bin/true) >"$tmp_dir/auto-stop-runs-json-terminal"
grep -Eq '"measured_runs":([6-9]|10)' "$tmp_dir/report.json"

if "$benchrun" --auto-stop --max-runs 2 --min-runs 3 -- /bin/true >"$tmp_dir/auto-stop-bad-range" 2>&1; then
    echo "auto-stop minimum greater than cap unexpectedly succeeded" >&2
    exit 1
fi

"$benchrun" --shell -- printf 'shell-mode-ok' >"$tmp_dir/shell"
grep -q "shell-mode-ok" "$tmp_dir/shell"

cat >"$tmp_dir/quiet-command" <<'EOF'
#!/bin/sh
printf 'should-be-hidden\n'
EOF
chmod +x "$tmp_dir/quiet-command"
"$benchrun" -q -- "$tmp_dir/quiet-command" >"$tmp_dir/quiet"
if grep -q "should-be-hidden" "$tmp_dir/quiet"; then
    echo "quiet mode leaked child stdout" >&2
    exit 1
fi

"$benchrun" -w 1 -n 1 -- /bin/sh -c 'exit 0' >"$tmp_dir/warmup"
grep -q "1/1 succeeded" "$tmp_dir/warmup"

"$benchrun" --verbose -- /bin/sh -c 'exit 0' >"$tmp_dir/verbose"
grep -q "Per-run results:" "$tmp_dir/verbose"
grep -q "run 1: succeeded" "$tmp_dir/verbose"

(cd "$tmp_dir" && "$benchrun" --json -- /bin/sh -c 'exit 0') >"$tmp_dir/json-terminal"
grep -q "Report written to report.json" "$tmp_dir/json-terminal"
grep -q '"schema_version":1' "$tmp_dir/report.json"
grep -q '"outcome":"succeeded"' "$tmp_dir/report.json"
grep -Eq '"wall_ms":\{"min":(0\.[0-9]*[1-9][0-9]*|[1-9][0-9]*([.][0-9]+)?),' "$tmp_dir/report.json"
grep -Eq '"wall_ms":.*"max":(0\.[0-9]*[1-9][0-9]*|[1-9][0-9]*([.][0-9]+)?)([,}]|$)' "$tmp_dir/report.json"

(cd "$tmp_dir" && "$benchrun" --runs-json -- /bin/sh -c 'exit 0') >"$tmp_dir/runs-json-terminal"
grep -q "Report written to report.json" "$tmp_dir/runs-json-terminal"
grep -q '"schema_version":1' "$tmp_dir/report.json"
grep -q '"runs":' "$tmp_dir/report.json"

(cd "$tmp_dir" && "$benchrun" --csv -- /bin/sh -c 'exit 0') >"$tmp_dir/csv-terminal"
grep -q "Report written to report.csv" "$tmp_dir/csv-terminal"
grep -q 'run_index,phase,outcome' "$tmp_dir/report.csv"
grep -q 'measured,succeeded' "$tmp_dir/report.csv"

mkdir "$tmp_dir/dataset inputs"
printf 'alpha\n' >"$tmp_dir/dataset inputs/alpha.txt"
printf 'zeta\n' >"$tmp_dir/dataset inputs/zeta.txt"
mkdir "$tmp_dir/dataset inputs/nested"
printf 'hidden\n' >"$tmp_dir/dataset inputs/.hidden"
cat >"$tmp_dir/capture-datasets" <<'EOF'
#!/bin/sh
printf '%s\n' "$#" >>"$BENCHRUN_COUNT_LOG"
for dataset do
    name=$(basename "$dataset")
    printf '%s\n' "$name" >>"$BENCHRUN_DATASET_LOG"
done
printf 'target-output\n'
EOF
chmod +x "$tmp_dir/capture-datasets"

BENCHRUN_COUNT_LOG="$tmp_dir/normal-counts" \
BENCHRUN_DATASET_LOG="$tmp_dir/normal-datasets" \
    "$benchrun" --data-set "$tmp_dir/dataset inputs" -- "$tmp_dir/capture-datasets" \
    >"$tmp_dir/dataset-directory"
test "$(cat "$tmp_dir/normal-counts")" = 3
printf 'alpha.txt\nnested\nzeta.txt\n' >"$tmp_dir/expected-datasets"
cmp "$tmp_dir/expected-datasets" "$tmp_dir/normal-datasets"
grep -q "1/1 succeeded" "$tmp_dir/dataset-directory"

BENCHRUN_COUNT_LOG="$tmp_dir/file-counts" \
BENCHRUN_DATASET_LOG="$tmp_dir/file-datasets" \
    "$benchrun" --data-set "$tmp_dir/dataset inputs/alpha.txt" -- "$tmp_dir/capture-datasets" \
    >"$tmp_dir/dataset-file"
test "$(cat "$tmp_dir/file-counts")" = 1
test "$(cat "$tmp_dir/file-datasets")" = alpha.txt

BENCHRUN_COUNT_LOG="$tmp_dir/shell-counts" \
BENCHRUN_DATASET_LOG="$tmp_dir/shell-datasets" \
    "$benchrun" --shell --data-set "$tmp_dir/dataset inputs/alpha.txt" \
    -- "$tmp_dir/capture-datasets" >"$tmp_dir/dataset-shell"
test "$(cat "$tmp_dir/shell-counts")" = 1
test "$(cat "$tmp_dir/shell-datasets")" = alpha.txt

(cd "$tmp_dir" && BENCHRUN_COUNT_LOG="$tmp_dir/time-com-counts" \
    BENCHRUN_DATASET_LOG="$tmp_dir/time-com-datasets" \
    "$benchrun" --data-set "$tmp_dir/dataset inputs" --time-com --runs 2 \
        -- "$tmp_dir/capture-datasets") >"$tmp_dir/time-com-terminal"
test ! -s "$tmp_dir/time-com-terminal"
test "$(wc -l <"$tmp_dir/time-com-counts" | tr -d ' ')" = 6
test "$(wc -l <"$tmp_dir/time-com-datasets" | tr -d ' ')" = 6
printf 'alpha.txt\nalpha.txt\nnested\nnested\nzeta.txt\nzeta.txt\n' >"$tmp_dir/expected-time-com-datasets"
cmp "$tmp_dir/expected-time-com-datasets" "$tmp_dir/time-com-datasets"
printf 'alpha.txt,nested,zeta.txt\n' >"$tmp_dir/expected-time-com-header"
head -n 1 "$tmp_dir/report.csv" >"$tmp_dir/time-com-header"
cmp "$tmp_dir/expected-time-com-header" "$tmp_dir/time-com-header"
test "$(wc -l <"$tmp_dir/report.csv" | tr -d ' ')" = 3
if grep -q "target-output" "$tmp_dir/report.csv"; then
    echo "time-com CSV contains target output" >&2
    exit 1
fi

if "$benchrun" --time-com -- /bin/true >"$tmp_dir/time-com-missing-data-set" 2>&1; then
    echo "--time-com without --data-set unexpectedly succeeded" >&2
    exit 1
fi
grep -q -- "--time-com requires --data-set" "$tmp_dir/time-com-missing-data-set"

if "$benchrun" --data-set "$tmp_dir/missing-dataset" -- /bin/true \
    >"$tmp_dir/dataset-missing" 2>&1; then
    echo "missing dataset path unexpectedly succeeded" >&2
    exit 1
fi
grep -q -- "--data-set path" "$tmp_dir/dataset-missing"

"$benchrun" --cwd "$tmp_dir" --env BENCHRUN_SMOKE=ok --clear-env --null-stdin -- \
    /bin/sh -c 'test "$BENCHRUN_SMOKE" = ok && test -d . && test ! -t 0' \
    >"$tmp_dir/controls"

printf 'fixture-input' >"$tmp_dir/stdin"
"$benchrun" --stdin-file "$tmp_dir/stdin" -- /bin/sh -c 'test "$(cat)" = fixture-input' \
    >"$tmp_dir/stdin-test"
grep -q "1/1 succeeded" "$tmp_dir/stdin-test"

if "$benchrun" -m 1 -- /bin/sh -c 'exit 0' >"$tmp_dir/memory-limit" 2>&1; then
    echo "memory limit unexpectedly allowed /bin/sh" >&2
    exit 1
fi
grep -Eq 'setrlimit|failed|cannot allocate|Error:' "$tmp_dir/memory-limit"

"$benchrun" -- /bin/sh -c 'exit 0' >"$tmp_dir/success"
if "$benchrun" -- /bin/sh -c 'exit 3' >"$tmp_dir/failure"; then
    echo "non-zero command unexpectedly succeeded" >&2
    exit 1
fi
grep -q "1 failed" "$tmp_dir/failure"

if "$benchrun" -- /bin/sh -c 'kill -TERM $$' >"$tmp_dir/signal"; then
    echo "signaled command unexpectedly succeeded" >&2
    exit 1
fi
grep -q "1 failed" "$tmp_dir/signal"

if "$benchrun" -t 50 -- /bin/sh -c \
    '(/bin/sleep 0.25; printf survived >"$1") & wait' sh "$tmp_dir/timeout-descendant-marker" \
    >"$tmp_dir/timeout"; then
    echo "timeout unexpectedly succeeded" >&2
    exit 1
fi
grep -q "1 timed out" "$tmp_dir/timeout"
sleep 0.3
if test -e "$tmp_dir/timeout-descendant-marker"; then
    echo "timed-out descendant is still running" >&2
    exit 1
fi

# Optional custom-program benchmark checks. This block is intentionally
# commented so the generic smoke suite has no repository-specific dependency.
# Contributors can set the executable and arguments for their own program.
#
# custom_program=/path/to/custom-program
# custom_args="argument1 argument2"
#
# "$benchrun" -r 2 -w 1 -- "$custom_program" $custom_args >"$tmp_dir/custom-r-w"
# grep -q "2/2 succeeded" "$tmp_dir/custom-r-w"
# grep -q "(2 runs, 1 warmup)" "$tmp_dir/custom-r-w"
#
# "$benchrun" -w 1 -n 2 --verbose -- "$custom_program" $custom_args >"$tmp_dir/custom-verbose"
# grep -q "warmup 1: succeeded" "$tmp_dir/custom-verbose"
# grep -q "run 1: succeeded" "$tmp_dir/custom-verbose"
# grep -q "2/2 succeeded" "$tmp_dir/custom-verbose"
#
# "$benchrun" -n 2 --json -- "$custom_program" $custom_args >"$tmp_dir/custom-json"
# grep -q '"status":{"total":2,"succeeded":2,"failed":0,"timed_out":0}' "$tmp_dir/custom-json"
# grep -q '"aggregation":"successful_runs"' "$tmp_dir/custom-json"
#
# "$benchrun" -n 2 --runs-json -- "$custom_program" $custom_args >"$tmp_dir/custom-runs-json"
# grep -q '"phase":"measured"' "$tmp_dir/custom-runs-json"
# grep -q '"outcome":"succeeded"' "$tmp_dir/custom-runs-json"
#
# "$benchrun" -n 2 --csv -- "$custom_program" $custom_args >"$tmp_dir/custom-csv"
# grep -q '0,measured,succeeded' "$tmp_dir/custom-csv"
# grep -q '1,measured,succeeded' "$tmp_dir/custom-csv"
#
# "$benchrun" --shell -- "$custom_program" $custom_args >"$tmp_dir/custom-shell"
# grep -q "1/1 succeeded" "$tmp_dir/custom-shell"
