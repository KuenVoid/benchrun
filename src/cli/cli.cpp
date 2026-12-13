#include "cli.h"

#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>

namespace {
struct FlagSpec {
    std::string_view short_name;
    std::string_view long_name;
    std::string_view value_hint;
    std::string_view description;
    bool takes_value;
    void (*apply)(Config&, std::string_view, std::string_view);
};

std::uint64_t parse_u64(std::string_view sv, std::string_view flag_name) {
    if (sv.empty())
        throw std::invalid_argument(std::string(flag_name) + " should be non-empty");
    std::uint64_t output = 0;
    const char* begin = sv.data();
    const char* end = begin + sv.size();
    auto [ptr, ec] = std::from_chars(begin, end, output);

    if (ec == std::errc::result_out_of_range)
        throw std::invalid_argument(std::string(flag_name) + " is out of range");
    if (ec != std::errc{} || ptr != end)
        throw std::invalid_argument(std::string(flag_name) + " must be a non-negative integer");
    return output;
}

double parse_nonnegative_double(std::string_view sv, std::string_view flag_name) {
    if (sv.empty())
        throw std::invalid_argument(std::string(flag_name) +
                                    " must be a non-negative finite number of milliseconds");
    double output = 0.0;
    const char* begin = sv.data();
    const char* end = begin + sv.size();
    const auto [ptr, ec] = std::from_chars(begin, end, output);
    if (ec != std::errc{} || ptr != end || !std::isfinite(output) || output < 0.0)
        throw std::invalid_argument(std::string(flag_name) +
                                    " must be a non-negative finite number of milliseconds");
    return output;
}

template <bool Config::* Field> void set_flag(Config& cfg, std::string_view, std::string_view) {
    cfg.*Field = true;
}

void set_auto_stop(Config& cfg, std::string_view, std::string_view) {
    cfg.auto_stop = true;
    cfg.adaptive = true;
}

template <std::string Config::* Field> void set_string(Config& cfg, std::string_view val, std::string_view) {
    cfg.*Field = std::string(val);
}

template <auto Config::* Field, std::uint64_t Min = 0> void set_u64(Config& cfg, std::string_view val, std::string_view flag_name) {
    auto parsed = parse_u64(val, flag_name);
    if (parsed < Min)
        throw std::invalid_argument(std::string(flag_name) + " must be >= " + std::to_string(Min));
    using MemberT = std::remove_reference_t<decltype(cfg.*Field)>;
    if (parsed > std::numeric_limits<MemberT>::max())
        throw std::invalid_argument(std::string(flag_name) + " is out of range");
    cfg.*Field = static_cast<MemberT>(parsed);
}

void set_runs(Config& cfg, std::string_view val, std::string_view flag_name) {
    set_u64<&Config::runs, 1>(cfg, val, flag_name);
    cfg.runs_explicit = true;
}

void set_adaptive_min(Config& cfg, std::string_view val, std::string_view flag_name) {
    set_u64<&Config::min_runs, 1>(cfg, val, flag_name);
    cfg.min_runs_explicit = true;
    cfg.adaptive = true;
}

void set_adaptive_max(Config& cfg, std::string_view val, std::string_view flag_name) {
    set_u64<&Config::max_runs, 1>(cfg, val, flag_name);
    cfg.max_runs_explicit = true;
    cfg.adaptive = true;
}

void set_target_time(Config& cfg, std::string_view val, std::string_view flag_name) {
    set_u64<&Config::target_time_ms>(cfg, val, flag_name);
    cfg.adaptive = true;
}

void set_tolerance(Config& cfg, std::string_view val, std::string_view flag_name) {
    cfg.tolerance_ms = parse_nonnegative_double(val, flag_name);
    cfg.tolerance_explicit = true;
}

void set_stable_count(Config& cfg, std::string_view val, std::string_view flag_name) {
    set_u64<&Config::stable_count, 1>(cfg, val, flag_name);
    cfg.stable_count_explicit = true;
}

void set_duration(Config& cfg, std::string_view val, std::string_view flag_name) {
    set_target_time(cfg, val, flag_name);
}

void set_env(Config& cfg, std::string_view val, std::string_view flag_name) {
    if (val.find('=') == std::string_view::npos)
        throw std::invalid_argument(std::string(flag_name) + " requires KEY=VALUE");
    cfg.env.emplace_back(val);
}

void set_data_set(Config& cfg, std::string_view val, std::string_view flag_name) {
    if (val.empty())
        throw std::invalid_argument(std::string(flag_name) + " requires a non-empty path");
    cfg.data_set = std::string(val);
}

constexpr std::array<FlagSpec, 27> kFlags = {{
    {"-r", "--runs", "<int>", "Number of benchmark runs (default: 1)", true, &set_runs},
    {"-n", "--runs", "<int>", "Alias for -r/--runs", true, &set_runs},
    {"", "--min-runs", "<int>", "Minimum measured runs in adaptive mode (default: 1)", true, &set_adaptive_min},
    {"", "--max-runs", "<int>", "Maximum measured runs in adaptive mode", true, &set_adaptive_max},
    {"", "--target-time", "<ms>", "Stop adaptive mode after elapsed target time", true, &set_target_time},
    {"", "--duration", "<ms>", "Alias for --target-time", true, &set_duration},
    {"", "--auto-stop", "", "Stop adaptive mode after timings stabilize (default max: 500 runs)", false, &set_auto_stop},
    {"", "--tolerance", "<ms>", "Maximum timing difference considered stable (default: 100 ms)", true, &set_tolerance},
    {"", "--stable-count", "<runs>", "Consecutive stable comparisons required (default: 5)", true, &set_stable_count},
    {"-w", "--warmup", "<int>", "Number of warmup runs (default: 0)", true, &set_u64<&Config::warmup>},
    {"-q", "--quiet", "", "Suppress child stdout and stderr", false, &set_flag<&Config::quiet>},
    {"-s", "--shell", "", "Run command via /bin/sh -c", false, &set_flag<&Config::use_shell>},
    {"-t", "--timeout", "<ms>", "Kill child after timeout in ms (0 = off)", true, &set_u64<&Config::timeout_ms>},
    {"-m", "--max-mem", "<MB>", "Memory limit in MB via RLIMIT_AS (0 = off)", true, &set_u64<&Config::max_mem_mb>},
    {"", "--json", "", "Write benchmark results to report.json", false, &set_flag<&Config::json_output>},
    {"", "--verbose", "", "Print individual warmup and measured runs", false, &set_flag<&Config::verbose>},
    {"", "--runs-json", "", "Write per-run JSON records to report.json", false, &set_flag<&Config::runs_json>},
    {"", "--csv", "", "Write measured per-run records to report.csv", false, &set_flag<&Config::csv_output>},
    {"", "--data-set", "<path>", "Use a file or directory of benchmark input datasets", true, &set_data_set},
    {"", "--time-com", "", "Benchmark each dataset separately and write CSV only", false, &set_flag<&Config::time_com>},
    {"", "--cli", "", "Open the interactive benchmark interface", false, &set_flag<&Config::interactive_cli>},
    {"", "--cwd", "<path>", "Set the child working directory", true, &set_string<&Config::cwd>},
    {"", "--env", "<KEY=VALUE>", "Set a child environment variable (repeatable)", true, &set_env},
    {"", "--clear-env", "", "Clear the inherited environment", false, &set_flag<&Config::clear_env>},
    {"", "--stdin-file", "<path>", "Read child stdin from a file", true, &set_string<&Config::stdin_file>},
    {"", "--null-stdin", "", "Connect child stdin to /dev/null", false, &set_flag<&Config::null_stdin>},
    {"-h", "--help", "", "Show this help message", false, &set_flag<&Config::show_help>},
}};

const FlagSpec* find_flag(std::string_view token) {
    for (const auto& spec : kFlags) {
        if ((!spec.short_name.empty() && token == spec.short_name) || (!spec.long_name.empty() && token == spec.long_name))
            return &spec;
    }
    return nullptr;
}

} // namespace

Config parse_cli(int argc, char** argv) {
    Config result;
    for (int i = 1; i < argc; ++i) {
        std::string_view arg = argv[i];
        if (arg == "--") {
            for (int n = i + 1; n < argc; ++n)
                result.command.push_back(argv[n]);
            break;
        }

        if (const FlagSpec* spec = find_flag(arg)) {
            std::string_view val;
            if (spec->takes_value) {
                if (i + 1 >= argc)
                    throw std::invalid_argument(std::string(arg) + " requires a value");
                val = argv[++i];
            }
            spec->apply(result, val, arg);
            if (result.interactive_cli) {
                if (argc != 2 || i != 1)
                    throw std::invalid_argument("--cli cannot be combined with other options or commands");
                return result;
            }
            continue;
        }

        if (!arg.empty() && arg.front() == '-' && arg != "-")
            throw std::invalid_argument("unknown flag: " + std::string(arg));

        for (int n = i; n < argc; ++n)
            result.command.push_back(argv[n]);

        if (result.command.empty() && !result.show_help)
            throw std::invalid_argument("missing command");

        break;
    }
    if (result.auto_stop && !result.max_runs_explicit)
        result.max_runs = 500;
    if (result.command.empty() && !result.show_help)
        throw std::invalid_argument("missing command");
    return result;
}

void validate_config(const Config& cfg) {
    if (cfg.interactive_cli)
        return;
    if (cfg.show_help)
        return;
    if (cfg.command.empty())
        throw std::invalid_argument("missing command");
    if (cfg.runs == 0)
        throw std::invalid_argument("--runs must be >= 1");
    if (cfg.adaptive && cfg.runs_explicit)
        throw std::invalid_argument("--runs/-n/-r cannot be used together with adaptive run flags");
    if (!cfg.auto_stop && cfg.tolerance_explicit)
        throw std::invalid_argument("--tolerance requires --auto-stop");
    if (!cfg.auto_stop && cfg.stable_count_explicit)
        throw std::invalid_argument("--stable-count requires --auto-stop");
    if (cfg.auto_stop && cfg.max_runs == 0)
        throw std::invalid_argument("--auto-stop requires a finite --max-runs limit");
    if (cfg.adaptive && cfg.max_runs > 0 && cfg.min_runs > cfg.max_runs)
        throw std::invalid_argument("--min-runs must be <= --max-runs");
    if (!cfg.stdin_file.empty() && cfg.null_stdin)
        throw std::invalid_argument("--stdin-file and --null-stdin cannot be used together");
    if (cfg.time_com && cfg.data_set.empty())
        throw std::invalid_argument("--time-com requires --data-set <path>");
    if (cfg.time_com && (cfg.json_output || cfg.runs_json || cfg.csv_output))
        throw std::invalid_argument("--time-com cannot be combined with --json, --runs-json, or --csv");
    if (cfg.time_com && cfg.verbose)
        throw std::invalid_argument("--verbose cannot be used with --time-com");
}

void print_help(const char* prog_name) {
    const char* name = (prog_name && prog_name[0] != '\0') ? prog_name : "benchrun";
    std::cout << "Usage: " << name << "[OPTIONS] [--] <command> [args]\n\n" << "Options:\n";
    constexpr int kFlagColWidth = 24;
    for (const auto& spec : kFlags) {
        std::string left = spec.short_name.empty() ? "    " + std::string(spec.long_name)
                                                   : std::string(spec.short_name) + ", " + std::string(spec.long_name);
        if (!spec.value_hint.empty()) {
            left += ' ';
            left += spec.value_hint;
        }
        std::cout << " " << std::left << std::setw(kFlagColWidth) << left << spec.description << '\n';
    }
}
