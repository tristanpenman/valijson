#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

/**
 * Checks that the implementations of parseDouble() read numbers the same way.
 *
 * double_parser_variant.cpp is compiled once for each implementation:
 * std::from_chars, fast_float::from_chars and std::istringstream.
 */

bool parseDoubleFromChars(const std::string &input, double &result);
bool parseDoubleFastFloat(const std::string &input, double &result);
bool parseDoubleStream(const std::string &input, double &result);

namespace {

void compare(const std::string &input, const char *name, bool expectedParsed,
        double expected, bool parsed, double actual)
{
    if (parsed != expectedParsed ||
            (parsed && std::memcmp(&expected, &actual, sizeof(double)) != 0)) {
        std::fprintf(stderr, "'%s': from_chars %d %.17g, %s %d %.17g\n",
                input.c_str(), expectedParsed, expected, name, parsed, actual);
        std::abort();
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    const std::string input(reinterpret_cast<const char *>(data), size);

    double fromChars = 0;
    const bool parsedFromChars = parseDoubleFromChars(input, fromChars);
    if (parsedFromChars && !std::isfinite(fromChars)) {
        std::fprintf(stderr, "'%s': %g is not finite\n", input.c_str(), fromChars);
        std::abort();
    }

    double fastFloat = 0;
    const bool parsedFastFloat = parseDoubleFastFloat(input, fastFloat);
    compare(input, "fast_float", parsedFromChars, fromChars, parsedFastFloat, fastFloat);

    double stream = 0;
    const bool parsedStream = parseDoubleStream(input, stream);
#ifdef _LIBCPP_VERSION
    // The streams of libc++ do not read subnormal numbers
    if (parsedFromChars && std::fpclassify(fromChars) == FP_SUBNORMAL) {
        return 0;
    }
#endif
    compare(input, "istringstream", parsedFromChars, fromChars, parsedStream, stream);

    return 0;
}
