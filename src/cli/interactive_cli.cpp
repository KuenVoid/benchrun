#include "interactive_cli.h"

#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cerrno>
#include <iomanip>
#include <iostream>
#include <limits>
#include <poll.h>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <termios.h>
#include <unistd.h>
#include <utility>
#include <vector>

#include "cli.h"
#include "datasets.h"
#include "reporter.h"
#include "runner.h"
#include "stats.h"

namespace {
struct Session {
    std::string program;
    Config config;
    std::string status;
};

class TerminalScreen {
public:
    bool enter() {
        if (tcgetattr(STDIN_FILENO, &original_) != 0)
            return false;
        termios raw = original_;
        raw.c_lflag &= static_cast<tcflag_t>(~(ICANON | ECHO));
        raw.c_cc[VMIN] = 1;
        raw.c_cc[VTIME] = 0;
        if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) != 0)
            return false;
        active_ = true;
        std::cout << "\033[?1049h\033[?25l";
        return true;
    }

    void leave() {
        if (!active_)
            return;
        std::cout << "\033[?25h\033[?1049l" << std::flush;
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &original_);
        active_ = false;
    }

    ~TerminalScreen() {
        leave();
    }

    void draw(const Session& session, int selected) {
        const Config& cfg = session.config;
        std::cout << "\033[2J\033[H"
                  << "benchrun interactive\n"
                  << "--------------------\n"
                  << "Program: " << (session.program.empty() ? "(not set)" : session.program) << '\n'
                  << "Dataset: " << (cfg.data_set.empty() ? "(none)" : cfg.data_set) << '\n'
                  << "Runs: " << cfg.runs << "    Warmups: " << cfg.warmup
                  << "    Mode: " << (cfg.adaptive ? "adaptive" : "fixed") << '\n'
                  << "Time-com: " << (cfg.time_com ? "on" : "off")
                  << "    Output: " << output_name(cfg) << "\n\n";
        constexpr const char* labels[] = {
            "Set program", "Set dataset",
            "Measured runs", "Warmups",
            "Toggle time-com", "Toggle adaptive",
            "Advanced settings", "Output format",
            "Run benchmark", "Exit",
        };
        constexpr int kRows = 5;
        constexpr int kColumns = 2;
        constexpr int kLabelWidth = 28;
        for (int row = 0; row < kRows; ++row) {
            for (int col = 0; col < kColumns; ++col) {
                const int item = row * kColumns + col;
                const bool highlighted = item == selected;
                std::cout << (highlighted ? "\033[7m" : "")
                          << (highlighted ? "> " : "  ")
                          << std::left << std::setw(kLabelWidth) << labels[item]
                          << (highlighted ? "\033[0m" : "");
                if (col == 0)
                    std::cout << "    ";
            }
            std::cout << '\n';
        }
        std::cout << "\nArrows or h/j/k/l: move    Enter: select"
                  << "    Backspace: reset choice    R: reset all    i: prompt    q: quit\n";
        if (!session.status.empty())
            std::cout << session.status << '\n';
        std::cout << std::flush;
    }

    int read_key() const {
        char key = 0;
        ssize_t count;
        do {
            count = read(STDIN_FILENO, &key, 1);
        } while (count < 0 && errno == EINTR);
        if (count != 1)
            return -1;
        if (key != '\033')
            return static_cast<unsigned char>(key);

        const int introducer = read_key_with_timeout(100);
        if (introducer != '[' && introducer != 'O')
            return '\033';
        for (int i = 0; i < 8; ++i) {
            const int sequence_char = read_key_with_timeout(50);
            if (sequence_char < 0)
                return '\033';
            switch (sequence_char) {
            case 'A': return 'k';
            case 'B': return 'j';
            case 'C': return 'l';
            case 'D': return 'h';
            default:
                if (sequence_char >= 'A' && sequence_char <= 'Z')
                    return '\033';
            }
        }
        return '\033';
    }

private:
    static const char* output_name(const Config& cfg) {
        if (cfg.time_com)
            return "time-com CSV";
        if (cfg.json_output)
            return "JSON";
        if (cfg.runs_json)
            return "runs JSON";
        if (cfg.csv_output)
            return "CSV";
        return "terminal";
    }

    int read_key_with_timeout(int timeout_ms) const {
        pollfd input{STDIN_FILENO, POLLIN, 0};
        int ready;
        do {
            ready = poll(&input, 1, timeout_ms);
        } while (ready < 0 && errno == EINTR);
        if (ready <= 0 || (input.revents & POLLIN) == 0)
            return -1;

        char key = 0;
        ssize_t count;
        do {
            count = read(STDIN_FILENO, &key, 1);
        } while (count < 0 && errno == EINTR);
        return count == 1 ? static_cast<unsigned char>(key) : -1;
    }

    termios original_{};
    bool active_ = false;
};

std::string trim(std::string value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

bool parse_u64(std::string_view text, std::uint64_t& value) {
    if (text.empty())
        return false;
    std::uint64_t parsed = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), parsed);
    if (error != std::errc{} || end != text.data() + text.size())
        return false;
    value = parsed;
    return true;
}

bool parse_size(std::string_view text, std::size_t& value) {
    std::uint64_t parsed = 0;
    if (!parse_u64(text, parsed) || parsed > std::numeric_limits<std::size_t>::max())
        return false;
    value = static_cast<std::size_t>(parsed);
    return true;
}

bool parse_nonnegative_double(std::string_view text, double& value) {
    if (text.empty())
        return false;
    double parsed = 0.0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), parsed);
    if (error != std::errc{} || end != text.data() + text.size() ||
        !std::isfinite(parsed) || parsed < 0.0)
        return false;
    value = parsed;
    return true;
}

bool parse_switch(std::string_view text, bool& value) {
    if (text == "on" || text == "true" || text == "yes" || text == "1") {
        value = true;
        return true;
    }
    if (text == "off" || text == "false" || text == "no" || text == "0") {
        value = false;
        return true;
    }
    return false;
}

void set_output(Config& cfg, std::string_view mode) {
    cfg.json_output = mode == "json";
    cfg.runs_json = mode == "runs-json";
    cfg.csv_output = mode == "csv";
    if (mode == "terminal") {
        cfg.json_output = false;
        cfg.runs_json = false;
        cfg.csv_output = false;
    }
}

bool set_option(Session& session, std::string_view name, std::string_view value,
                std::string& error) {
    Config& cfg = session.config;
    std::size_t size_value = 0;
    std::uint64_t u64_value = 0;
    bool bool_value = false;
    double double_value = 0.0;

    if (name == "program") {
        if (value.empty()) {
            error = "Program command cannot be empty.";
            return false;
        }
        session.program = std::string(value);
    } else if (name == "dataset" || name == "data-set") {
        cfg.data_set = value == "clear" ? "" : std::string(value);
    } else if (name == "runs") {
        if (!parse_size(value, size_value) || size_value == 0) {
            error = "Runs must be a positive integer.";
            return false;
        }
        cfg.runs = size_value;
        cfg.runs_explicit = true;
    } else if (name == "warmup") {
        if (!parse_size(value, size_value)) {
            error = "Warmups must be a non-negative integer.";
            return false;
        }
        cfg.warmup = size_value;
    } else if (name == "min-runs") {
        if (!parse_size(value, size_value) || size_value == 0) {
            error = "Minimum runs must be a positive integer.";
            return false;
        }
        cfg.min_runs = size_value;
        cfg.min_runs_explicit = true;
        cfg.adaptive = true;
        cfg.runs_explicit = false;
    } else if (name == "max-runs") {
        if (value == "unlimited") {
            cfg.max_runs = 0;
            cfg.max_runs_explicit = false;
        } else if (!parse_size(value, size_value) || size_value == 0) {
            error = "Maximum runs must be positive or 'unlimited'.";
            return false;
        } else {
            cfg.max_runs = size_value;
            cfg.max_runs_explicit = true;
        }
        cfg.adaptive = true;
        cfg.runs_explicit = false;
    } else if (name == "target-time" || name == "duration") {
        if (!parse_u64(value, u64_value)) {
            error = "Target time must be a non-negative integer number of milliseconds.";
            return false;
        }
        cfg.target_time_ms = u64_value;
        cfg.adaptive = true;
        cfg.runs_explicit = false;
    } else if (name == "tolerance") {
        if (!parse_nonnegative_double(value, double_value)) {
            error = "Tolerance must be a non-negative finite number of milliseconds.";
            return false;
        }
        cfg.tolerance_ms = double_value;
        cfg.tolerance_explicit = true;
    } else if (name == "stable-count") {
        if (!parse_size(value, size_value) || size_value == 0) {
            error = "Stable count must be a positive integer.";
            return false;
        }
        cfg.stable_count = size_value;
        cfg.stable_count_explicit = true;
    } else if (name == "timeout") {
        if (!parse_u64(value, u64_value)) {
            error = "Timeout must be a non-negative integer number of milliseconds.";
            return false;
        }
        cfg.timeout_ms = u64_value;
    } else if (name == "max-mem") {
        if (!parse_size(value, size_value)) {
            error = "Memory limit must be a non-negative integer number of MB.";
            return false;
        }
        cfg.max_mem_mb = size_value;
    } else if (name == "time-com" || name == "auto-stop" || name == "adaptive" ||
               name == "quiet" || name == "verbose" || name == "clear-env" ||
               name == "null-stdin") {
        if (!parse_switch(value, bool_value)) {
            error = "Use on/off for boolean settings.";
            return false;
        }
        if (name == "time-com") {
            cfg.time_com = bool_value;
            if (bool_value) {
                cfg.json_output = cfg.runs_json = cfg.csv_output = cfg.verbose = false;
            }
        } else if (name == "adaptive") {
            cfg.adaptive = bool_value;
            if (bool_value) {
                cfg.runs_explicit = false;
            } else {
                cfg.auto_stop = false;
                cfg.min_runs = 1;
                cfg.max_runs = 0;
                cfg.target_time_ms = 0;
                cfg.min_runs_explicit = false;
                cfg.max_runs_explicit = false;
                cfg.tolerance_explicit = false;
                cfg.stable_count_explicit = false;
            }
        } else if (name == "auto-stop") {
            cfg.auto_stop = bool_value;
            cfg.adaptive = bool_value || cfg.adaptive;
            if (bool_value) {
                cfg.runs_explicit = false;
                if (!cfg.max_runs_explicit)
                    cfg.max_runs = 500;
            } else if (!cfg.max_runs_explicit) {
                cfg.max_runs = 0;
            }
        } else if (name == "quiet") {
            cfg.quiet = bool_value;
        } else if (name == "verbose") {
            cfg.verbose = bool_value;
        } else if (name == "clear-env") {
            cfg.clear_env = bool_value;
        } else {
            cfg.null_stdin = bool_value;
        }
    } else if (name == "cwd") {
        cfg.cwd = value == "clear" ? "" : std::string(value);
    } else if (name == "stdin-file") {
        cfg.stdin_file = value == "clear" ? "" : std::string(value);
    } else if (name == "env") {
        if (value.find('=') == std::string_view::npos) {
            error = "Environment entries must use KEY=VALUE.";
            return false;
        }
        cfg.env.emplace_back(value);
    } else if (name == "env-clear") {
        cfg.env.clear();
    } else if (name == "output") {
        if (value != "terminal" && value != "json" &&
            value != "runs-json" && value != "csv") {
            error = "Output must be terminal, json, runs-json, or csv.";
            return false;
        }
        set_output(cfg, value);
    } else {
        error = "Unknown setting: " + std::string(name);
        return false;
    }
    return true;
}

void clear_adaptive_if_unused(Config& cfg) {
    if (!cfg.auto_stop && !cfg.min_runs_explicit &&
        !cfg.max_runs_explicit && cfg.target_time_ms == 0) {
        cfg.adaptive = false;
        cfg.min_runs = 1;
        cfg.max_runs = 0;
        cfg.tolerance_ms = 100.0;
        cfg.stable_count = 5;
        cfg.tolerance_explicit = false;
        cfg.stable_count_explicit = false;
    }
}

bool clear_option(Session& session, std::string_view name, std::string& error) {
    Config& cfg = session.config;
    if (name == "program") {
        session.program.clear();
    } else if (name == "dataset" || name == "data-set") {
        cfg.data_set.clear();
    } else if (name == "runs") {
        cfg.runs = 1;
        cfg.runs_explicit = false;
    } else if (name == "warmup") {
        cfg.warmup = 0;
    } else if (name == "min-runs") {
        cfg.min_runs = 1;
        cfg.min_runs_explicit = false;
        clear_adaptive_if_unused(cfg);
    } else if (name == "max-runs") {
        cfg.max_runs_explicit = false;
        cfg.max_runs = cfg.auto_stop ? 500 : 0;
        clear_adaptive_if_unused(cfg);
    } else if (name == "target-time" || name == "duration") {
        cfg.target_time_ms = 0;
        clear_adaptive_if_unused(cfg);
    } else if (name == "adaptive") {
        cfg.adaptive = false;
        cfg.auto_stop = false;
        cfg.min_runs = 1;
        cfg.min_runs_explicit = false;
        cfg.max_runs = 0;
        cfg.max_runs_explicit = false;
        cfg.target_time_ms = 0;
        cfg.tolerance_ms = 100.0;
        cfg.stable_count = 5;
        cfg.tolerance_explicit = false;
        cfg.stable_count_explicit = false;
    } else if (name == "auto-stop") {
        cfg.auto_stop = false;
        cfg.tolerance_ms = 100.0;
        cfg.stable_count = 5;
        cfg.tolerance_explicit = false;
        cfg.stable_count_explicit = false;
        if (!cfg.max_runs_explicit)
            cfg.max_runs = 0;
        clear_adaptive_if_unused(cfg);
    } else if (name == "tolerance") {
        cfg.tolerance_ms = 100.0;
        cfg.tolerance_explicit = false;
    } else if (name == "stable-count") {
        cfg.stable_count = 5;
        cfg.stable_count_explicit = false;
    } else if (name == "time-com") {
        cfg.time_com = false;
    } else if (name == "timeout") {
        cfg.timeout_ms = 0;
    } else if (name == "max-mem") {
        cfg.max_mem_mb = 0;
    } else if (name == "cwd") {
        cfg.cwd.clear();
    } else if (name == "stdin-file") {
        cfg.stdin_file.clear();
        cfg.null_stdin = false;
    } else if (name == "null-stdin") {
        cfg.null_stdin = false;
    } else if (name == "env" || name == "env-clear") {
        cfg.env.clear();
    } else if (name == "clear-env") {
        cfg.clear_env = false;
    } else if (name == "quiet") {
        cfg.quiet = false;
    } else if (name == "verbose") {
        cfg.verbose = false;
    } else if (name == "output") {
        set_output(cfg, "terminal");
    } else if (name == "shell") {
        error = "Shell parsing is always enabled in interactive mode.";
        return false;
    } else {
        error = "Unknown setting: " + std::string(name);
        return false;
    }
    return true;
}

void clear_all(Session& session) {
    session = Session{};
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

void run_benchmark(Session& session) {
    Config cfg = session.config;
    if (session.program.empty()) {
        std::cerr << "Set a program before starting a benchmark.\n";
        return;
    }
    cfg.command = {session.program};
    cfg.use_shell = true;
    if (cfg.json_output || cfg.runs_json || cfg.csv_output || cfg.time_com)
        cfg.quiet = true;

    try {
        validate_config(cfg);
        std::vector<DatasetPath> datasets;
        if (!cfg.data_set.empty())
            datasets = resolve_datasets(cfg.data_set);

        if (cfg.time_com) {
            std::vector<DatasetMeasurements> measurements;
            measurements.reserve(datasets.size());
            bool failed = false;
            for (const DatasetPath& dataset : datasets) {
                Config dataset_cfg = cfg;
                dataset_cfg.command[0] += " " + shell_quote(dataset.path);
                const BenchmarkExecution execution = run_benchmark(dataset_cfg);
                if (execution.error) {
                    std::cerr << "benchrun: " << execution.error->operation << " failed";
                    if (!execution.error->message.empty())
                        std::cerr << ": " << execution.error->message;
                    std::cerr << '\n';
                    return;
                }
                for (const RunResult& run : execution.results.measured)
                    failed = failed || run.outcome != RunOutcome::succeeded;
                measurements.push_back({dataset.name, execution.results.measured});
            }
            if (print_time_complexity_report(measurements) && failed)
                std::cerr << "benchrun: one or more dataset runs failed\n";
            return;
        }

        for (const DatasetPath& dataset : datasets)
            cfg.command[0] += " " + shell_quote(dataset.path);
        const BenchmarkExecution execution = run_benchmark(cfg);
        if (execution.error) {
            std::cerr << "benchrun: " << execution.error->operation << " failed";
            if (!execution.error->message.empty())
                std::cerr << ": " << execution.error->message;
            std::cerr << '\n';
            return;
        }
        const BenchmarkSummary summary = compute_stats(execution.results.measured);
        print_report(cfg, summary, execution.results.warmups, execution.results.measured);
    } catch (const std::invalid_argument& error) {
        std::cerr << "benchrun: " << error.what() << '\n';
    } catch (const std::runtime_error& error) {
        std::cerr << "benchrun: " << error.what() << '\n';
    }
}

void show_settings(const Session& session) {
    const Config& cfg = session.config;
    std::cout << "Program: " << (session.program.empty() ? "(not set)" : session.program)
              << "\nDataset: " << (cfg.data_set.empty() ? "(none)" : cfg.data_set)
              << "\nRuns: " << cfg.runs << "\nWarmups: " << cfg.warmup
              << "\nAdaptive: " << (cfg.adaptive ? "on" : "off")
              << "\nAuto-stop: " << (cfg.auto_stop ? "on" : "off")
              << "\nMinimum runs: " << cfg.min_runs
              << "\nMaximum runs: " << (cfg.max_runs == 0 ? "unlimited" : std::to_string(cfg.max_runs))
              << "\nTarget time: " << cfg.target_time_ms << " ms"
              << "\nTolerance: " << cfg.tolerance_ms << " ms"
              << "\nStable count: " << cfg.stable_count
              << "\nTime-com: " << (cfg.time_com ? "on" : "off")
              << "\nTimeout: " << cfg.timeout_ms << " ms"
              << "\nMemory limit: " << cfg.max_mem_mb << " MB"
              << "\nWorking directory: " << (cfg.cwd.empty() ? "(inherited)" : cfg.cwd)
              << "\nEnvironment entries: " << cfg.env.size()
              << "\nClear environment: " << (cfg.clear_env ? "on" : "off")
              << "\nStdin file: " << (cfg.stdin_file.empty() ? "(inherited)" : cfg.stdin_file)
              << "\nNull stdin: " << (cfg.null_stdin ? "on" : "off")
              << "\nOutput: " << (cfg.time_com ? "time-com CSV" :
                    cfg.json_output ? "JSON" : cfg.runs_json ? "runs JSON" :
                    cfg.csv_output ? "CSV" : "terminal")
              << "\nQuiet: " << (cfg.quiet ? "on" : "off")
              << "\nVerbose: " << (cfg.verbose ? "on" : "off")
              << "\nCommand parsing: shell syntax\n";
}

void print_prompt_help() {
    std::cout
        << "BENCHRUN INTERACTIVE COMMANDS\n"
        << "  help                         Show this help\n"
        << "  show                         Show current configuration\n"
        << "  run                          Run the configured benchmark\n"
        << "  back                         Return to the full-screen menu\n"
        << "  quit                         Exit the interactive session\n\n"
        << "PROGRAM AND DATASETS\n"
        << "  program <command>            Set target command (shell syntax)\n"
        << "  dataset <path>               Set dataset file or directory\n"
        << "  env <KEY=VALUE>              Add/replace a child environment value\n\n"
        << "RUN COUNTS\n"
        << "  runs <count>                 Fixed measured runs (default: 1)\n"
        << "  warmup <count>               Warmups (default: 0)\n"
        << "  set adaptive on|off          Enable/disable adaptive run controls\n"
        << "  set min-runs <count>         Adaptive minimum (default: 1)\n"
        << "  set max-runs <count|unlimited>\n"
        << "                               Adaptive cap; auto-stop defaults to 500\n"
        << "  set target-time <ms>         Adaptive accumulated-time target\n"
        << "  set auto-stop on|off         Stop after stable timings\n"
        << "  set tolerance <ms>           Stability tolerance (default: 100)\n"
        << "  set stable-count <count>     Stable comparisons (default: 5)\n\n"
        << "EXECUTION AND OUTPUT\n"
        << "  set timeout <ms>             Per-run timeout (0 disables)\n"
        << "  set max-mem <MB>             Address-space limit (0 disables)\n"
        << "  set cwd <path>               Child working directory\n"
        << "  set clear-env on|off         Clear inherited environment\n"
        << "  set stdin-file <path>        Read child stdin from a file\n"
        << "  set null-stdin on|off        Connect child stdin to /dev/null\n"
        << "  set quiet on|off             Suppress child output\n"
        << "  set verbose on|off           Print individual run records\n"
        << "  set output terminal|json|runs-json|csv\n"
        << "                               Select the report format\n"
        << "  set time-com on|off          Compare each dataset; writes report.csv\n"
        << "  set env-clear on             Clear configured child environment entries\n\n"
        << "CLEARING SETTINGS\n"
        << "  clear <setting>              Reset one setting to its default\n"
        << "  clear --all                  Reset program and all settings\n"
        << "  clear env                    Remove configured environment entries\n"
        << "  clear adaptive               Reset adaptive options as a group\n\n"
        << "Booleans accept on/off, true/false, yes/no, or 1/0. "
        << "Use 'help' for this reference.";
}

void command_prompt(Session& session, bool& quit) {
    std::string line;
    while (!quit) {
        std::cout << "benchrun> " << std::flush;
        if (!std::getline(std::cin, line)) {
            quit = true;
            return;
        }
        std::istringstream input(line);
        std::string command;
        input >> command;
        std::string argument;
        std::getline(input, argument);
        argument = trim(argument);

        if (command == "quit" || command == "exit") {
            quit = true;
        } else if (command == "back") {
            return;
        } else if (command == "help") {
            print_prompt_help();
            std::cout << '\n';
        } else if (command == "show") {
            show_settings(session);
        } else if (command == "run") {
            run_benchmark(session);
        } else if (command == "clear") {
            std::istringstream clear_args(argument);
            std::string setting;
            clear_args >> setting;
            std::string extra;
            clear_args >> extra;
            if (setting == "--all" && extra.empty()) {
                clear_all(session);
                std::cout << "Program and all settings reset to defaults.\n";
            } else if (setting.empty() || !extra.empty()) {
                std::cerr << "Usage: clear <setting> | clear --all\n";
            } else {
                std::string error;
                if (!clear_option(session, setting, error))
                    std::cerr << error << '\n';
                else
                    std::cout << "Cleared " << setting << ".\n";
            }
        } else if (command == "program" || command == "dataset" ||
                   command == "runs" || command == "warmup" || command == "env") {
            const std::string name = command == "program" ? "program" :
                                     command == "dataset" ? "dataset" :
                                     command == "runs" ? "runs" :
                                     command == "warmup" ? "warmup" : "env";
            std::string error;
            if (!set_option(session, name, argument, error))
                std::cerr << error << '\n';
        } else if (command == "set") {
            std::istringstream settings(argument);
            std::string name;
            settings >> name;
            std::string value;
            std::getline(settings, value);
            value = trim(value);
            if (name.empty()) {
                std::cerr << "Usage: set <name> <value>\n";
            } else {
                std::string error;
                if (!set_option(session, name, value, error))
                    std::cerr << error << '\n';
            }
        } else if (!command.empty()) {
            std::cerr << "Unknown command: " << command << " (type help)\n";
        }
    }
}

void edit_selected(Session& session, int selected) {
    std::string name;
    std::string prompt;
    const Config& cfg = session.config;
    switch (selected) {
    case 0: name = "program"; prompt = "Program command: "; break;
    case 1: name = "dataset"; prompt = "Dataset file or directory (empty to clear): "; break;
    case 2: name = "runs"; prompt = "Measured runs [" + std::to_string(cfg.runs) + "]: "; break;
    case 3: name = "warmup"; prompt = "Warmups [" + std::to_string(cfg.warmup) + "]: "; break;
    default: return;
    }

    std::cout << prompt << std::flush;
    std::string value;
    std::getline(std::cin, value);
    if (value.empty() && (name == "runs" || name == "warmup"))
        return;
    if (value.empty() && name == "dataset")
        value = "clear";
    std::string error;
    if (!set_option(session, name, value, error))
        std::cerr << error << '\n';
}

void cycle_output(Session& session) {
    Config& cfg = session.config;
    if (cfg.time_com) {
        session.status = "Time-com mode always writes its comparison CSV.";
        return;
    }
    const std::string current = cfg.json_output ? "json" :
                                cfg.runs_json ? "runs-json" :
                                cfg.csv_output ? "csv" : "terminal";
    const std::string next = current == "terminal" ? "json" :
                             current == "json" ? "runs-json" :
                             current == "runs-json" ? "csv" : "terminal";
    set_output(cfg, next);
    session.status = "Output format: " + next;
}

void reset_advanced_settings(Session& session) {
    constexpr std::string_view settings[] = {
        "adaptive", "auto-stop", "tolerance", "stable-count", "time-com",
        "timeout", "max-mem", "cwd", "env", "clear-env", "stdin-file",
        "null-stdin", "quiet", "verbose", "output",
    };
    std::string error;
    for (const std::string_view setting : settings) {
        if (!clear_option(session, setting, error)) {
            session.status = error;
            return;
        }
    }
}

void reset_selected_choice(Session& session, int selected) {
    if (selected == 6) {
        reset_advanced_settings(session);
        if (session.status.empty())
            session.status = "Advanced settings reset to defaults.";
        return;
    }

    constexpr std::string_view setting_by_choice[] = {
        "program", "dataset", "runs", "warmup",
        "time-com", "adaptive", "", "output",
    };
    if (selected >= 0 &&
        selected < static_cast<int>(std::size(setting_by_choice)) &&
        !setting_by_choice[selected].empty()) {
        std::string error;
        if (clear_option(session, setting_by_choice[selected], error))
            session.status = "Reset " + std::string(setting_by_choice[selected]) + ".";
        else
            session.status = error;
    } else {
        session.status = "The selected item has no resettable setting.";
    }
}

void pause_for_enter() {
    std::cout << "\nPress Enter to return..." << std::flush;
    std::string unused;
    std::getline(std::cin, unused);
}
} // namespace

int run_interactive_cli() {
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        std::cerr << "benchrun: --cli requires an interactive terminal\n";
        return 1;
    }

    Session session;
    TerminalScreen screen;
    if (!screen.enter()) {
        std::cerr << "benchrun: cannot initialize interactive terminal\n";
        return 1;
    }

    bool quit = false;
    int selected = 0;
    while (!quit) {
        screen.draw(session, selected);
        const int key = screen.read_key();
        if (key < 0)
            break;
        session.status.clear();
        if (key == 'q') {
            quit = true;
        } else if (key == 'R') {
            clear_all(session);
            session.status = "Program and all settings reset to defaults.";
        } else if (key == '\b' || key == 127) {
            reset_selected_choice(session, selected);
        } else if (key == 'i') {
            screen.leave();
            command_prompt(session, quit);
            if (!quit && !screen.enter()) {
                std::cerr << "benchrun: cannot restore interactive terminal\n";
                return 1;
            }
        } else if (key == 'h' && selected % 2 == 1) {
            --selected;
        } else if (key == 'l' && selected % 2 == 0) {
            ++selected;
        } else if (key == 'j' && selected < 8) {
            selected += 2;
        } else if (key == 'k' && selected >= 2) {
            selected -= 2;
        } else if (key == '\r' || key == '\n') {
            switch (selected) {
            case 0:
            case 1:
            case 2:
            case 3:
                screen.leave();
                edit_selected(session, selected);
                pause_for_enter();
                if (!screen.enter()) {
                    std::cerr << "benchrun: cannot restore interactive terminal\n";
                    return 1;
                }
                break;
            case 4: {
                std::string error;
                const bool enable = !session.config.time_com;
                set_option(session, "time-com", enable ? "on" : "off", error);
                session.status = error.empty() ? "Time-com: " +
                    std::string(enable ? "on" : "off") : error;
                break;
            }
            case 5: {
                std::string error;
                const bool enable = !session.config.adaptive;
                set_option(session, "adaptive", enable ? "on" : "off", error);
                session.status = error.empty() ? "Adaptive mode: " +
                    std::string(enable ? "on" : "off") : error;
                break;
            }
            case 6:
                screen.leave();
                command_prompt(session, quit);
                if (!quit && !screen.enter()) {
                    std::cerr << "benchrun: cannot restore interactive terminal\n";
                    return 1;
                }
                break;
            case 7:
                cycle_output(session);
                break;
            case 8:
                screen.leave();
                run_benchmark(session);
                pause_for_enter();
                if (!screen.enter()) {
                    std::cerr << "benchrun: cannot restore interactive terminal\n";
                    return 1;
                }
                break;
            case 9:
                quit = true;
                break;
            }
        }
    }
    screen.leave();
    return 0;
}
