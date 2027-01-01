#pragma once

#include <cstddef>
#include <deque>
#include <functional>
#include <map>
#include <string>

#include <valijson/subschema.hpp>

namespace valijson {

/**
 * @brief  Subschemas created while parsing a schema, by URI and JSON Pointer
 */
struct SchemaRegistry: std::map<std::string, const Subschema *>
{
    /// Functions that populate subschemas that have been created, but were
    /// nested too deeply to be populated recursively
    std::deque<std::function<void()>> pending;

    /// Number of subschemas that are currently being populated recursively
    size_t recursionDepth = 0;
};

}  // namespace valijson
