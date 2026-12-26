// Compiles parseDouble() with the implementation selected by the defines that
// this file is compiled with, as a function named by DOUBLE_PARSER_FUNCTION.
// The implementation is put in its own namespace, so that each variant can be
// linked into the same program.

#include <charconv>
#include <locale>
#include <sstream>
#include <string>
#include <system_error>

#ifdef VALIJSON_HAS_FAST_FLOAT_FROM_CHARS
#include <fast_float/fast_float.h>
#endif

namespace DOUBLE_PARSER_NAMESPACE {
#include <valijson/internal/double_parser.hpp>
}

bool DOUBLE_PARSER_FUNCTION(const std::string &input, double &result)
{
    return DOUBLE_PARSER_NAMESPACE::valijson::internal::parseDouble(input, result);
}
