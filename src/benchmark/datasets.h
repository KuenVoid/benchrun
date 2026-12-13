#pragma once

#include <string>
#include <vector>

/** One resolved file or immediate directory entry used as benchmark input. */
struct DatasetPath {
    std::string name;
    std::string path;
};

/** Resolves a dataset file or a directory's sorted, non-hidden entries. */
std::vector<DatasetPath> resolve_datasets(const std::string& data_set);
