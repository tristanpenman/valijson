#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

#include <valijson/internal/uri.hpp>

using namespace valijson::internal::uri;

namespace {

void check(bool condition, int line)
{
    if (!condition) {
        std::fprintf(stderr, "Check on line %d failed\n", line);
        std::abort();
    }
}

#define CHECK(condition) check((condition), __LINE__)

/// Whether a path starting with '/' contains a '.' or '..' segment
bool hasDotSegment(const std::string &path)
{
    size_t start = 1;
    while (start <= path.size()) {
        const size_t end = std::min(path.find('/', start), path.size());
        const std::string segment = path.substr(start, end - start);
        if (segment == "." || segment == "..") {
            return true;
        }
        start = end + 1;
    }

    return false;
}

} // namespace

/**
 * Resolves a URI reference against a base URI. The input is split at the
 * first newline into the base URI and the reference.
 */
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    const std::string input(reinterpret_cast<const char *>(data), size);
    const size_t separator = input.find('\n');
    if (separator == std::string::npos) {
        return 0;
    }

    const std::string base = input.substr(0, separator);
    const std::string reference = input.substr(separator + 1);

    // Splitting and joining a URI reference does not change it
    CHECK(detail::joinUri(detail::splitUri(base)) == base);
    CHECK(detail::joinUri(detail::splitUri(reference)) == reference);

    const std::string result = resolveRelativeUri(base, reference);

    // Absolute references are returned as-is
    if (isUriAbsolute(reference) || isUrn(reference)) {
        CHECK(result == reference);
        return 0;
    }

    const detail::UriComponents components = detail::splitUri(result);

    // The fragment is always taken from the reference
    CHECK(components.fragment == detail::splitUri(reference).fragment);

    // The scheme is always taken from the base URI
    CHECK(components.scheme == detail::splitUri(base).scheme);

    // Dot segments are removed from absolute paths, except for the '/.' that
    // keeps a path starting with '//' from being read as an authority. A
    // reference without a path keeps the path of the base URI unchanged.
    const bool referenceHasPath = !detail::splitUri(reference).path.empty() ||
            detail::splitUri(reference).authority.has_value();
    if (referenceHasPath && !components.path.empty() && components.path[0] == '/') {
        const bool dotPrefix = !components.authority &&
                components.path.compare(0, 4, "/.//") == 0;
        CHECK(!hasDotSegment(dotPrefix ? components.path.substr(2) : components.path));
    }

    // A path without an authority is not read as one, and a relative path
    // does not start with a scheme
    if (!components.authority) {
        CHECK(components.path.compare(0, 2, "//") != 0);
    }

    // Resolving the result against itself only drops its fragment
    detail::UriComponents withoutFragment = components;
    withoutFragment.fragment.reset();
    CHECK(resolveRelativeUri(result, "") == detail::joinUri(withoutFragment));

    return 0;
}
