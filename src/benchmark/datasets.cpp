#include "datasets.h"

#include <algorithm>
#include <filesystem>
#include <stdexcept>
#include <system_error>

namespace {
namespace fs = std::filesystem;
}

std::vector<DatasetPath> resolve_datasets(const std::string& data_set) {
    std::error_code error;
    const fs::path input = fs::absolute(data_set, error).lexically_normal();
    if (error)
        throw std::runtime_error("cannot resolve --data-set path: " + error.message());

    const fs::file_status status = fs::status(input, error);
    if (error)
        throw std::runtime_error("cannot access --data-set path '" + input.string() +
                                 "': " + error.message());
    if (fs::is_regular_file(status))
        return {{input.filename().string(), input.string()}};
    if (!fs::is_directory(status))
        throw std::runtime_error("--data-set must be a regular file or directory: " +
                                 input.string());

    std::vector<DatasetPath> datasets;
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
              [](const DatasetPath& left, const DatasetPath& right) {
                  return left.name < right.name;
              });
    if (datasets.empty())
        throw std::runtime_error("--data-set directory contains no non-hidden entries: " +
                                 input.string());
    return datasets;
}
