#pragma once

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include <valijson/internal/regex.hpp>

namespace valijson {
namespace internal {
namespace uri {

/**
 * @brief  Find the end of the scheme of a URI, as defined in RFC 3986,
 *         section 3.1
 *
 * A scheme consists of a letter followed by any number of letters, digits,
 * '+', '-' and '.' characters, and is terminated by ':'.
 *
 * @param  uri  URI to check
 *
 * @return position of the ':' that terminates the scheme, if \p uri starts
 *         with a scheme
 */
inline std::optional<size_t> findSchemeEnd(const std::string &uri)
{
    const auto isAlpha = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    };

    if (uri.empty() || !isAlpha(uri[0])) {
        return std::nullopt;
    }

    for (size_t i = 1; i < uri.size(); ++i) {
        const char c = uri[i];
        if (c == ':') {
            return i;
        }
        if (!isAlpha(c) && (c < '0' || c > '9') && c != '+' && c != '-' &&
            c != '.') {
            return std::nullopt;
        }
    }

    return std::nullopt;
}

/**
 * @brief  Check whether a URI is absolute, i.e. whether it starts with a
 *         scheme
 *
 * URIs do not need an authority to be absolute, so this includes URIs such as
 * 'tag:example.com,2025:schema' and 'urn:example:schema'.
 */
inline bool isUriAbsolute(const std::string &uri)
{
    return findSchemeEnd(uri).has_value();
}

/**
 * @brief  Check whether a URI is a URN
 *
 * This function validates that the URI matches the RFC 8141 spec.
 *
 * Example: urn:isbn:978-3-16-148410-0
 */
inline bool isUrn(const std::string &documentUri) {
    static const internal::regex pattern(
        R"(^((urn)|(URN)):(?!urn:)([a-zA-Z0-9][a-zA-Z0-9-]{1,31})(:[-a-zA-Z0-9\\._~%!$&'()\/*+,;=]+)+(\?[-a-zA-Z0-9\\._~%!$&'()\/*+,;:=]+){0,1}(#[-a-zA-Z0-9\\._~%!$&'()\/*+,;:=]+){0,1}$)");

    return internal::regex_match(documentUri, pattern);
}

namespace detail {

/// Components of a URI reference, as defined in RFC 3986, section 3
struct UriComponents
{
    std::optional<std::string> scheme;
    std::optional<std::string> authority;
    std::string path;
    std::optional<std::string> query;
    std::optional<std::string> fragment;
};

/**
 * @brief  Split a URI reference into its components (RFC 3986, appendix B)
 */
inline UriComponents splitUri(const std::string &uri)
{
    UriComponents components;
    size_t pos = 0;

    if (const auto schemeEnd = findSchemeEnd(uri)) {
        components.scheme = uri.substr(0, *schemeEnd);
        pos = *schemeEnd + 1;
    }

    if (uri.compare(pos, 2, "//") == 0) {
        const size_t authorityEnd = std::min(uri.find_first_of("/?#", pos + 2), uri.size());
        components.authority = uri.substr(pos + 2, authorityEnd - pos - 2);
        pos = authorityEnd;
    }

    const size_t pathEnd = std::min(uri.find_first_of("?#", pos), uri.size());
    components.path = uri.substr(pos, pathEnd - pos);
    pos = pathEnd;

    if (pos < uri.size() && uri[pos] == '?') {
        const size_t queryEnd = std::min(uri.find('#', pos), uri.size());
        components.query = uri.substr(pos + 1, queryEnd - pos - 1);
        pos = queryEnd;
    }

    if (pos < uri.size() && uri[pos] == '#') {
        components.fragment = uri.substr(pos + 1);
    }

    return components;
}

/**
 * @brief  Recompose a URI reference from its components (RFC 3986, section
 *         5.3)
 */
inline std::string joinUri(const UriComponents &components)
{
    std::string uri;
    if (components.scheme) {
        uri += *components.scheme + ':';
    }
    if (components.authority) {
        uri += "//" + *components.authority;
    }
    uri += components.path;
    if (components.query) {
        uri += '?' + *components.query;
    }
    if (components.fragment) {
        uri += '#' + *components.fragment;
    }

    return uri;
}

/**
 * @brief  Remove '.' and '..' segments from an absolute path, as defined in
 *         RFC 3986, section 5.2.4
 *
 * Empty segments are significant, so they are kept.
 *
 * @param  path  path starting with '/'
 */
inline std::string removeDotSegments(const std::string &path)
{
    std::vector<std::string> segments;
    bool trailingSlash = false;
    size_t start = 1;
    while (true) {
        const size_t end = std::min(path.find('/', start), path.size());
        const bool last = end == path.size();
        const std::string segment = path.substr(start, end - start);
        if (segment == "." || segment == "..") {
            if (segment == ".." && !segments.empty()) {
                segments.pop_back();
            }
            trailingSlash = last;
        } else {
            segments.push_back(segment);
            trailingSlash = false;
        }
        if (last) {
            break;
        }
        start = end + 1;
    }

    std::string output;
    for (const std::string &segment : segments) {
        output += '/';
        output += segment;
    }
    if (output.empty() || trailingSlash) {
        output += '/';
    }

    return output;
}

/**
 * @brief  Normalise '.' and '..' segments of a relative path
 *
 * Valijson also resolves references against relative resolution scopes, such
 * as the relative path of a schema file, which RFC 3986 does not define.
 * Leading '..' segments are kept, so that the path stays relative.
 */
inline std::string normaliseRelativePath(const std::string &path)
{
    std::vector<std::string> segments;
    std::string segment;
    for (const char c : path) {
        if (c == '/') {
            if (segment == "..") {
                if (!segments.empty() && segments.back() != "..") {
                    segments.pop_back();
                } else {
                    segments.push_back(segment);
                }
            } else if (!segment.empty() && segment != ".") {
                segments.push_back(segment);
            }
            segment.clear();
        } else {
            segment += c;
        }
    }
    if (segment == "..") {
        if (!segments.empty() && segments.back() != "..") {
            segments.pop_back();
        } else {
            segments.push_back(segment);
        }
    } else if (!segment.empty() && segment != ".") {
        segments.push_back(segment);
    }

    std::string normalisedPath;
    for (auto itr = segments.begin(); itr != segments.end(); ++itr) {
        if (itr != segments.begin()) {
            normalisedPath += '/';
        }
        normalisedPath += *itr;
    }

    // A path ending in '/' or in a '.' or '..' segment keeps its trailing slash
    const bool endsWithDotSegment = (segment == "." || segment == "..") &&
            path.size() > segment.size();
    const bool trailingSlash = (!path.empty() && path[path.size() - 1] == '/') ||
            endsWithDotSegment;
    if (trailingSlash &&
            (normalisedPath.empty() || normalisedPath[normalisedPath.size() - 1] != '/')) {
        normalisedPath += '/';
    }

    return normalisedPath;
}

inline std::string removeDotSegmentsFromPath(const std::string &path)
{
    return !path.empty() && path[0] == '/'
            ? removeDotSegments(path)
            : normaliseRelativePath(path);
}

} // namespace detail

/**
 * Resolve a relative URI reference within a given scope, as defined in
 * RFC 3986, section 5.2.
 *
 * Absolute references, including URNs, are returned as-is. The resolution
 * scope may also be relative, e.g. the relative path of a schema file, in
 * which case the result stays relative.
 */
inline std::string resolveRelativeUri(
        const std::string &resolutionScope,
        const std::string &relativeUri)
{
    if (isUriAbsolute(relativeUri) || isUrn(relativeUri)) {
        return relativeUri;
    }

    const detail::UriComponents base = detail::splitUri(resolutionScope);
    const detail::UriComponents reference = detail::splitUri(relativeUri);

    detail::UriComponents target;
    target.scheme = base.scheme;
    target.fragment = reference.fragment;

    if (reference.authority) {
        target.authority = reference.authority;
        target.path = detail::removeDotSegmentsFromPath(reference.path);
        target.query = reference.query;
    } else {
        target.authority = base.authority;
        if (reference.path.empty()) {
            target.path = base.path;
            target.query = reference.query ? reference.query : base.query;
        } else {
            if (reference.path[0] == '/') {
                target.path = detail::removeDotSegmentsFromPath(reference.path);
            } else {
                // Merge paths (RFC 3986, section 5.2.3)
                std::string merged;
                if (base.authority && base.path.empty()) {
                    merged = "/" + reference.path;
                } else {
                    const size_t lastSlash = base.path.rfind('/');
                    merged = lastSlash == std::string::npos
                            ? reference.path
                            : base.path.substr(0, lastSlash + 1) + reference.path;
                }
                target.path = detail::removeDotSegmentsFromPath(merged);
            }
            target.query = reference.query;
        }
    }

    // Keep the path from being read as an authority (RFC 3986, section 3.3)
    // or its first segment as a scheme (RFC 3986, section 4.2)
    if (!target.authority) {
        if (target.path.compare(0, 2, "//") == 0) {
            target.path = "/." + target.path;
        } else if (!target.scheme &&
                target.path.find(':') < target.path.find('/')) {
            target.path = "./" + target.path;
        }
    }

    return detail::joinUri(target);
}

} // namespace uri
} // namespace internal
} // namespace valijson
