#include "cli.h"
#include "runner.h"
#include "stats.h"

#include <cassert>
#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

Config parse(std::initializer_list<std::string> arguments) {
    std::vector<std::string> values(arguments);
    std::vector<char*> argv;
    argv.reserve(values.size());
    for (auto& value : values)
        argv.push_back(value.data());
    return parse_cli(static_cast<int>(argv.size()), argv.data());
}

void test_cli_parsing() {
    const Config cfg = parse({"benchrun", "-n", "3", "--warmup", "2", "--json", "--", "/bin/echo", "hello"});
    assert(cfg.runs == 3);
    assert(cfg.warmup == 2);
    assert(cfg.json_output);
    assert((cfg.command == std::vector<std::string>{"/bin/echo", "hello"}));

    const Config datasets = parse({"benchrun", "--data-set", "inputs", "--time-com",
                                   "--runs", "3", "--", "/bin/echo"});
    assert(datasets.data_set == "inputs");
    assert(datasets.time_com);
    assert(datasets.runs == 3);
    validate_config(datasets);

    const Config interactive = parse({"benchrun", "--cli"});
    assert(interactive.interactive_cli);
    validate_config(interactive);

    bool rejected = false;
    try {
        parse({"benchrun", "--unknown", "/bin/true"});
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    assert(rejected);

    rejected = false;
    try {
        parse({"benchrun", "--cli", "--runs", "2"});
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    assert(rejected);

    for (const auto& args : {
             std::vector<std::string>{"benchrun", "--time-com", "--", "/bin/true"},
             std::vector<std::string>{"benchrun", "--data-set", "inputs", "--time-com", "--json",
                                      "--", "/bin/true"},
             std::vector<std::string>{"benchrun", "--data-set", "inputs", "--time-com", "--csv",
                                      "--", "/bin/true"},
         }) {
        rejected = false;
        try {
            std::vector<char*> argv;
            argv.reserve(args.size());
            for (const auto& arg : args)
                argv.push_back(const_cast<char*>(arg.c_str()));
            validate_config(parse_cli(static_cast<int>(argv.size()), argv.data()));
        } catch (const std::invalid_argument&) {
            rejected = true;
        }
        assert(rejected);
    }

    Config conflicting = parse({"benchrun", "--stdin-file", "input", "--null-stdin", "--", "/bin/true"});
    rejected = false;
    try {
        validate_config(conflicting);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    assert(rejected);

    const Config adaptive = parse({"benchrun", "--min-runs", "3", "--max-runs", "10",
                                   "--target-time", "500", "--", "/bin/true"});
    assert(adaptive.adaptive);
    assert(adaptive.min_runs == 3);
    assert(adaptive.max_runs == 10);
    assert(adaptive.target_time_ms == 500);

    const Config duration = parse({"benchrun", "--duration", "250", "--", "/bin/true"});
    assert(duration.adaptive);
    assert(duration.target_time_ms == 250);

    const Config auto_stop = parse({"benchrun", "--auto-stop", "--", "/bin/true"});
    assert(auto_stop.adaptive);
    assert(auto_stop.auto_stop);
    assert(auto_stop.tolerance_ms == 100.0);
    assert(auto_stop.stable_count == 5);
    assert(auto_stop.max_runs == 500);

    const Config auto_stop_custom = parse({"benchrun", "--stable-count", "3", "--tolerance", "1.5",
                                           "--auto-stop", "--max-runs", "20", "--", "/bin/true"});
    assert(auto_stop_custom.auto_stop);
    assert(auto_stop_custom.tolerance_ms == 1.5);
    assert(auto_stop_custom.stable_count == 3);
    assert(auto_stop_custom.max_runs == 20);

    rejected = false;
    try {
        validate_config(parse({"benchrun", "--runs", "5", "--min-runs", "2", "--", "/bin/true"}));
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    assert(rejected);

    rejected = false;
    try {
        validate_config(parse({"benchrun", "--runs", "5", "--auto-stop", "--", "/bin/true"}));
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    assert(rejected);

    for (const auto& args : {
             std::vector<std::string>{"benchrun", "--tolerance", "-1", "--", "/bin/true"},
             std::vector<std::string>{"benchrun", "--tolerance", "nan", "--", "/bin/true"},
             std::vector<std::string>{"benchrun", "--stable-count", "0", "--", "/bin/true"},
             std::vector<std::string>{"benchrun", "--auto-stop", "--tolerance", "invalid", "--", "/bin/true"},
         }) {
        rejected = false;
        try {
            std::vector<char*> argv;
            argv.reserve(args.size());
            for (const auto& arg : args)
                argv.push_back(const_cast<char*>(arg.c_str()));
            parse_cli(static_cast<int>(argv.size()), argv.data());
        } catch (const std::invalid_argument&) {
            rejected = true;
        }
        assert(rejected);
    }

    Config tolerance_without_auto_stop = parse({"benchrun", "--tolerance", "1", "--", "/bin/true"});
    rejected = false;
    try {
        validate_config(tolerance_without_auto_stop);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    assert(rejected);

    Config bad_range = parse({"benchrun", "--min-runs", "5", "--max-runs", "3", "--", "/bin/true"});
    rejected = false;
    try {
        validate_config(bad_range);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    assert(rejected);
}

void test_statistics() {
    const std::vector<RunResult> results = {
        {.wall_ms = 1.0, .user_ms = 2.0, .sys_ms = 3.0, .peak_rss_bytes = 10, .outcome = RunOutcome::succeeded},
        {.wall_ms = 3.0, .user_ms = 4.0, .sys_ms = 5.0, .peak_rss_bytes = 30, .outcome = RunOutcome::succeeded},
        {.outcome = RunOutcome::exited_nonzero},
        {.outcome = RunOutcome::timed_out},
    };

    const BenchmarkSummary summary = compute_stats(results);
    assert(summary.total_runs == 4);
    assert(summary.succeeded == 2);
    assert(summary.failed_runs == 1);
    assert(summary.timed_out_runs == 1);
    assert(summary.wall_ms.min == 1.0);
    assert(summary.wall_ms.max == 3.0);
    assert(summary.wall_ms.mean == 2.0);
    assert(summary.wall_ms.median == 2.0);
    assert(std::abs(summary.wall_ms.stddev - std::sqrt(2.0)) < 1e-12);
    assert(summary.peak_rss_bytes.mean == 20.0);
}

class FakeExecutor final : public CommandExecutor {
public:
    explicit FakeExecutor(std::vector<double> walls) : walls_(std::move(walls)) {}

    RunExecution execute(std::size_t run_index, bool warmup) override {
        return RunResult{
            .run_index = run_index,
            .warmup = warmup,
            .wall_ms = walls_[run_index < walls_.size() ? run_index : walls_.size() - 1],
            .outcome = RunOutcome::succeeded,
        };
    }

private:
    std::vector<double> walls_;
};

void test_adaptive_runs() {
    Config cfg;
    cfg.command = {"/bin/true"};
    cfg.adaptive = true;
    cfg.min_runs = 2;
    cfg.max_runs = 5;
    cfg.target_time_ms = 100;
    FakeExecutor target_then_stop({30.0, 40.0, 35.0});
    const BenchmarkExecution execution = run_benchmark(cfg, target_then_stop);
    assert(!execution.error);
    assert(execution.results.measured.size() == 3);
    assert(execution.results.measured.back().run_index == 2);

    Config max_cfg;
    max_cfg.command = {"/bin/true"};
    max_cfg.adaptive = true;
    max_cfg.min_runs = 1;
    max_cfg.max_runs = 3;
    max_cfg.target_time_ms = 1000;
    FakeExecutor max_stop({10.0, 10.0, 10.0});
    const BenchmarkExecution max_execution = run_benchmark(max_cfg, max_stop);
    assert(!max_execution.error);
    assert(max_execution.results.measured.size() == 3);

    Config min_cfg;
    min_cfg.command = {"/bin/true"};
    min_cfg.adaptive = true;
    min_cfg.min_runs = 3;
    min_cfg.max_runs = 0;
    min_cfg.target_time_ms = 0;
    FakeExecutor min_stop({1.0, 1.0, 1.0});
    const BenchmarkExecution min_execution = run_benchmark(min_cfg, min_stop);
    assert(!min_execution.error);
    assert(min_execution.results.measured.size() == 3);

    Config max_only_cfg;
    max_only_cfg.command = {"/bin/true"};
    max_only_cfg.adaptive = true;
    max_only_cfg.max_runs = 4;
    max_only_cfg.max_runs_explicit = true;
    FakeExecutor max_only({1.0, 1.0, 1.0, 1.0});
    const BenchmarkExecution max_only_execution = run_benchmark(max_only_cfg, max_only);
    assert(!max_only_execution.error);
    assert(max_only_execution.results.measured.size() == 4);
}

void test_auto_stop_runs() {
    Config cfg;
    cfg.command = {"/bin/true"};
    cfg.auto_stop = true;
    cfg.adaptive = true;
    cfg.tolerance_ms = 0.5;
    cfg.stable_count = 3;
    cfg.max_runs = 20;
    cfg.min_runs = 1;
    FakeExecutor stable({100.0, 100.0, 100.0, 100.0, 100.0, 100.0,
                         100.0, 100.0, 100.0, 100.0});
    const BenchmarkExecution stable_execution = run_benchmark(cfg, stable);
    assert(!stable_execution.error);
    assert(stable_execution.results.measured.size() == 8);

    cfg.stable_count = 3;
    FakeExecutor unstable({100.0, 100.0, 100.0, 100.0, 100.0,
                           100.0, 200.0, 100.0, 100.0, 100.0});
    const BenchmarkExecution unstable_execution = run_benchmark(cfg, unstable);
    assert(!unstable_execution.error);
    assert(unstable_execution.results.measured.size() == 10);

    cfg.min_runs = 12;
    FakeExecutor minimum({100.0, 100.0, 100.0, 100.0, 100.0,
                          100.0, 100.0, 100.0, 100.0, 100.0,
                          100.0, 100.0, 100.0, 100.0});
    const BenchmarkExecution minimum_execution = run_benchmark(cfg, minimum);
    assert(!minimum_execution.error);
    assert(minimum_execution.results.measured.size() == 14);

    cfg.min_runs = 1;
    cfg.target_time_ms = 1000;
    FakeExecutor target_and_stability({100.0, 100.0, 100.0, 100.0, 100.0,
                                       100.0, 100.0, 100.0, 100.0, 100.0});
    const BenchmarkExecution target_execution = run_benchmark(cfg, target_and_stability);
    assert(!target_execution.error);
    assert(target_execution.results.measured.size() == 10);

    cfg.target_time_ms = 0;
    cfg.min_runs = 1;
    cfg.max_runs = 4;
    cfg.tolerance_ms = 0.0;
    std::vector<double> increasing;
    for (std::size_t i = 0; i < 510; ++i)
        increasing.push_back(static_cast<double>(i + 1));
    FakeExecutor capped(increasing);
    const BenchmarkExecution capped_execution = run_benchmark(cfg, capped);
    assert(!capped_execution.error);
    assert(capped_execution.results.measured.size() == 4);

    cfg.max_runs = 0;
    FakeExecutor default_capped(std::move(increasing));
    const BenchmarkExecution default_capped_execution = run_benchmark(cfg, default_capped);
    assert(!default_capped_execution.error);
    assert(default_capped_execution.results.measured.size() == 500);
}

} // namespace

int main() {
    test_cli_parsing();
    test_statistics();
    test_adaptive_runs();
    test_auto_stop_runs();
}
