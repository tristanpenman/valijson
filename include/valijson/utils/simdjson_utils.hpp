#pragma once

#include <iostream>
#include <string>

#include <valijson/adapters/simdjson_adapter.hpp>

namespace valijson {
namespace utils {

inline bool loadDocument(const std::string &path,
                         adapters::SimdJsonDocument &document)
{
    // Load and parse schema, without copying the file for simdjson's padding
    const auto error = document.load(path);
    if (error == simdjson::IO_ERROR) {
        std::cerr << "Failed to load json from file '" << path << "'."
                  << std::endl;
        return false;
    }
    if (error != simdjson::SUCCESS) {
        std::cerr << "simdjson parsing error: "
                  << simdjson::error_message(error) << std::endl;
        return false;
    }

    return true;
}

}  // namespace utils
}  // namespace valijson
