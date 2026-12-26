#pragma once

#include <locale>
#include <sstream>
#include <string>

// This file provides alternative implementations for converting strings to
// double values. This addresses the fact that std::from_chars is not
// available in all standard libraries, and that some implementations of
// std::from_chars do not support floating-point types.
//
// We support three different implementations:
//
// 1. std::from_chars (C++17) - preferred if available, as indicated by
//                              the VALIJSON_HAS_STD_FROM_CHARS or compiler-
//                              specific preprocessor defines
//
// 2. fast_float::from_chars  - if VALIJSON_HAS_FAST_FLOAT_FROM_CHARS is
//                              defined, then we will use the fast_float
//                              library's implementation of from_chars
//
// 3. std::istringstream      - fallback if neither of the above are available
//
// The implementations differ in which strings they accept, so parseDouble()
// only accepts decimal numbers, and rejects numbers that are too large or too
// small to represent. The streams of libc++ do not read subnormal numbers, so
// the fallback rejects them there.
//

// attempt detection of std::from_chars support
#ifndef VALIJSON_HAS_STD_FROM_CHARS
#  if defined(_MSC_VER) && _MSC_VER >= 1915
#    define VALIJSON_HAS_STD_FROM_CHARS 1
#  elif defined(_LIBCPP_VERSION) && _LIBCPP_VERSION >= 200000
#    define VALIJSON_HAS_STD_FROM_CHARS 1
#  elif defined(_GLIBCXX_RELEASE) && _GLIBCXX_RELEASE >= 11
#    define VALIJSON_HAS_STD_FROM_CHARS 1
#  else
#    define VALIJSON_HAS_STD_FROM_CHARS 0
#  endif
#endif

// include the appropriate header for the available implementation
#if VALIJSON_HAS_STD_FROM_CHARS
#  include <charconv>
#elif defined(VALIJSON_HAS_FAST_FLOAT_FROM_CHARS)
#  include <fast_float/fast_float.h>
#endif

namespace valijson {
namespace internal {
namespace detail {

/**
 * @brief  Check whether a string is a decimal number that every implementation
 *         of parseDouble() reads the same way
 *
 * The number has an optional minus sign, digits with an optional decimal
 * point, and an optional exponent. A leading plus sign, infinity, NaN,
 * hexadecimal numbers and whitespace are not accepted, as only some of the
 * implementations accept them.
 *
 * @param  input  string to check
 *
 * @return \c true if \p input is a decimal number
 */
inline bool isDecimalNumber(const std::string &input)
{
    size_t i = 0;
    if (i < input.size() && input[i] == '-') {
        ++i;
    }

    size_t digits = 0;
    while (i < input.size() && input[i] >= '0' && input[i] <= '9') {
        ++i;
        ++digits;
    }
    if (i < input.size() && input[i] == '.') {
        ++i;
        while (i < input.size() && input[i] >= '0' && input[i] <= '9') {
            ++i;
            ++digits;
        }
    }
    if (digits == 0) {
        return false;
    }

    if (i < input.size() && (input[i] == 'e' || input[i] == 'E')) {
        ++i;
        if (i < input.size() && (input[i] == '+' || input[i] == '-')) {
            ++i;
        }
        const size_t exponentBegin = i;
        while (i < input.size() && input[i] >= '0' && input[i] <= '9') {
            ++i;
        }
        if (i == exponentBegin) {
            return false;
        }
    }

    return i == input.size();
}

/**
 * @brief  Check whether the significand of a decimal number has a digit other
 *         than zero
 */
inline bool hasNonZeroSignificand(const std::string &input)
{
    for (const char c : input) {
        if (c == 'e' || c == 'E') {
            break;
        }
        if (c >= '1' && c <= '9') {
            return true;
        }
    }

    return false;
}

} // namespace detail

inline bool parseDouble(const std::string &input, double &result)
{
    if (!detail::isDecimalNumber(input)) {
        return false;
    }

#if VALIJSON_HAS_STD_FROM_CHARS
    const char *begin = input.data();
    const char *end = begin + input.length();
    double value;
    const auto conversion = std::from_chars(begin, end, value);
    if (conversion.ec != std::errc() || conversion.ptr != end) {
        return false;
    }
#elif defined(VALIJSON_HAS_FAST_FLOAT_FROM_CHARS)
    const char *begin = input.data();
    const char *end = begin + input.length();
    double value;
    const auto conversion = fast_float::from_chars(begin, end, value);
    if (conversion.ec != std::errc() || conversion.ptr != end) {
        return false;
    }
#else
    std::istringstream stream(input);
    stream.imbue(std::locale::classic());
    stream >> std::noskipws;

    double value;
    if (!(stream >> value) || stream.peek() != std::char_traits<char>::eof()) {
        return false;
    }
#endif

    // A number that is too small to represent is rejected, as it is by
    // std::from_chars, rather than read as zero
    if (value == 0 && detail::hasNonZeroSignificand(input)) {
        return false;
    }

    result = value;
    return true;
}

} // namespace internal
} // namespace valijson
