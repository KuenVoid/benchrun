#include <algorithm>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "cli.h"
#include "reporter.h"
#include "runner.h"
#include "stats.h"

namespace {
namespace fs = std::filesystem;

struct Dataset {
    std::string name;
    std::string path;
};

std::vector<Dataset> resolve_datasets(const std::string& data_set) {
    std::error_code error;
    const fs::path input = fs::absolute(data_set, error).lexically_normal();
    if (error)
        throw std::runtime_error("cannot resolve --data-set path: " + error.message());

    const fs::file_status status = fs::status(input, error);
    if (error)
        throw std::runtime_error("cannot access --data-set path '" + input.string() +
                                 "': " + error.message());

    std::vector<Dataset> datasets;
    if (fs::is_regular_file(status)) {
        datasets.push_back({input.filename().string(), input.string()});
        return datasets;
    }
    if (!fs::is_directory(status))
        throw std::runtime_error("--data-set must be a regular file or directory: " +
                                 input.string());

    fs::directory_iterator entry(input, error);
    const fs::directory_iterator end;
    if (error)
        throw std::runtime_error("cannot enumerate --data-set directory '" +
                                 input.string() + "': " + error.message());
    while (entry != end) {
        const fs::path path = entry->path();
        const std::string name = path.filename().string();
        if (!name.empty() && name.front() != '.')
            datasets.push_back({name, path.lexically_normal().string()});
        entry.increment(error);
        if (error)
            throw std::runtime_error("cannot enumerate --data-set directory '" +
                                     input.string() + "': " + error.message());
    }

    std::sort(datasets.begin(), datasets.end(),
              [](const Dataset& left, const Dataset& right) {
                  return left.name < right.name;
              });
    if (datasets.empty())
        throw std::runtime_error("--data-set directory contains no non-hidden entries: " +
                                 input.string());
    return datasets;
}

std::string shell_quote(std::string_view value) {
    std::string quoted = "'";
    for (char ch : value) {
        if (ch == '\'')
            quoted += "'\\''";
        else
            quoted += ch;
    }
    quoted += '\'';
    return quoted;
}

void append_dataset_argument(Config& cfg, const Dataset& dataset) {
    cfg.command.push_back(cfg.use_shell ? shell_quote(dataset.path) : dataset.path);
}

void append_dataset_arguments(Config& cfg, const std::vector<Dataset>& datasets) {
    for (const Dataset& dataset : datasets)
        append_dataset_argument(cfg, dataset);
}
} // namespace

int main(int argc, char* argv[]) {
    Config cfg;
    try {
        cfg = parse_cli(argc, argv);
        validate_config(cfg);
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << '\n';
        print_help(argv[0]);
        return 1;
    }

    if (cfg.show_help) {
        print_help(argv[0]);
        return 0;
    }

    if (cfg.json_output || cfg.runs_json || cfg.csv_output || cfg.time_com)
        cfg.quiet = true;

    std::vector<Dataset> datasets;
    if (!cfg.data_set.empty()) {
        try {
            datasets = resolve_datasets(cfg.data_set);
        } catch (const std::exception& e) {
            std::cerr << "Error: " << e.what() << '\n';
            return 1;
        }
    }

    if (cfg.time_com) {
        std::vector<DatasetMeasurements> measurements;
        measurements.reserve(datasets.size());
        bool failed = false;
        for (const Dataset& dataset : datasets) {
            Config dataset_cfg = cfg;
            append_dataset_argument(dataset_cfg, dataset);
            const BenchmarkExecution execution = run_benchmark(dataset_cfg);
            if (execution.error) {
                std::cerr << "benchrun: " << execution.error->operation << " failed";
                if (!execution.error->message.empty())
                    std::cerr << ": " << execution.error->message;
                std::cerr << '\n';
                return 1;
            }
            for (const RunResult& run : execution.results.measured) {
                if (run.outcome != RunOutcome::succeeded)
                    failed = true;
            }
            measurements.push_back({dataset.name, execution.results.measured});
        }
        if (!print_time_complexity_report(measurements))
            return 1;
        return failed ? 1 : 0;
    }

    if (!datasets.empty())
        append_dataset_arguments(cfg, datasets);

    const auto execution = run_benchmark(cfg);
    if (execution.error) {
        std::cerr << "benchrun: " << execution.error->operation << " failed";
        if (!execution.error->message.empty())
            std::cerr << ": " << execution.error->message;
        std::cerr << '\n';
        return 1;
    }

    const BenchmarkSummary summary = compute_stats(execution.results.measured);
    if (!print_report(cfg, summary, execution.results.warmups, execution.results.measured))
        return 1;
    return (summary.failed_runs > 0 || summary.timed_out_runs > 0) ? 1 : 0;
}
