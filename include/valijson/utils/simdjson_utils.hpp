#pragma once

#include <iostream>
#include <string>

#include <valijson/adapters/simdjson_adapter.hpp>
#include <valijson/utils/file_utils.hpp>

namespace valijson {
namespace utils {

inline bool loadDocument(const std::string &path,
                         adapters::SimdJsonDocument &document)
{
    // Load schema JSON from file
    std::string file;
    if (!loadFile(path, file)) {
        std::cerr << "Failed to load json from file '" << path << "'."
                  << std::endl;
        return false;
    }

    // Parse schema
    const auto error = document.parse(file);
    if (error != simdjson::SUCCESS) {
        std::cerr << "simdjson parsing error: "
                  << simdjson::error_message(error) << std::endl;
        return false;
    }

    return true;
}

}  // namespace utils
}  // namespace valijson
