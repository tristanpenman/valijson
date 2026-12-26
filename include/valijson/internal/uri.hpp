#pragma once

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include <valijson/internal/ip_address.hpp>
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

namespace detail {

inline bool isAlpha(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

inline bool isDigit(char c)
{
    return c >= '0' && c <= '9';
}

inline bool isHexDigit(char c)
{
    return isDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

/// unreserved = ALPHA / DIGIT / "-" / "." / "_" / "~"
inline bool isUnreserved(char c)
{
    return isAlpha(c) || isDigit(c) || c == '-' || c == '.' || c == '_' ||
           c == '~';
}

/// sub-delims = "!" / "$" / "&" / "'" / "(" / ")" / "*" / "+" / "," / ";" / "="
inline bool isSubDelim(char c)
{
    switch (c) {
    case '!':
    case '$':
    case '&':
    case '\'':
    case '(':
    case ')':
    case '*':
    case '+':
    case ',':
    case ';':
    case '=':
        return true;
    default:
        return false;
    }
}

/**
 * @brief  Check that the range [begin, end) consists only of unreserved
 *         characters, sub-delims, percent-encoded octets and the characters
 *         in \p extra
 */
inline bool isEncodedRange(const std::string &s, size_t begin, size_t end,
                           const char *extra)
{
    for (size_t i = begin; i < end; ++i) {
        const char c = s[i];
        if (c == '%') {
            if (end - i < 3 || !isHexDigit(s[i + 1]) || !isHexDigit(s[i + 2])) {
                return false;
            }
            i += 2;
        } else if (!isUnreserved(c) && !isSubDelim(c) &&
                   (c == '\0' || std::strchr(extra, c) == nullptr)) {
            return false;
        }
    }

    return true;
}

/// IPvFuture = "v" 1*HEXDIG "." 1*( unreserved / sub-delims / ":" )
inline bool isIpvFuture(const std::string &s)
{
    if (s.size() < 4 || (s[0] != 'v' && s[0] != 'V')) {
        return false;
    }

    size_t i = 1;
    while (i < s.size() && isHexDigit(s[i])) {
        ++i;
    }

    if (i == 1 || i >= s.size() - 1 || s[i] != '.') {
        return false;
    }

    for (++i; i < s.size(); ++i) {
        if (!isUnreserved(s[i]) && !isSubDelim(s[i]) && s[i] != ':') {
            return false;
        }
    }

    return true;
}

/// authority = [ userinfo "@" ] host [ ":" port ]
inline bool isAuthority(const std::string &s, size_t begin, size_t end)
{
    // userinfo = *( unreserved / pct-encoded / sub-delims / ":" )
    const size_t at = s.find('@', begin);
    if (at != std::string::npos && at < end) {
        if (!isEncodedRange(s, begin, at, ":")) {
            return false;
        }
        begin = at + 1;
    }

    size_t hostEnd = end;
    if (begin < end && s[begin] == '[') {
        // IP-literal = "[" ( IPv6address / IPvFuture ) "]"
        const size_t close = s.find(']', begin);
        if (close == std::string::npos || close >= end) {
            return false;
        }

        const std::string literal = s.substr(begin + 1, close - begin - 1);
        if (!isIpv6Address(literal) && !isIpvFuture(literal)) {
            return false;
        }

        hostEnd = close + 1;
        if (hostEnd < end && s[hostEnd] != ':') {
            return false;
        }
    } else {
        // reg-name = *( unreserved / pct-encoded / sub-delims ), which also
        // covers IPv4address
        const size_t colon = s.find(':', begin);
        if (colon != std::string::npos && colon < end) {
            hostEnd = colon;
        }

        if (!isEncodedRange(s, begin, hostEnd, "")) {
            return false;
        }
    }

    // port = *DIGIT
    return hostEnd == end ||
           std::all_of(s.begin() + static_cast<std::ptrdiff_t>(hostEnd + 1),
                       s.begin() + static_cast<std::ptrdiff_t>(end), isDigit);
}

/**
 * @brief  Check the part of a URI or relative reference that follows the
 *         scheme
 *
 * Covers hier-part or relative-part, followed by optional query and fragment
 * components. For relative references, the first path segment must not
 * contain a colon (path-noscheme).
 */
inline bool isHierPartQueryFragment(const std::string &s, size_t begin,
                                    bool relative)
{
    const size_t fragmentStart = s.find('#', begin);
    const size_t end =
        fragmentStart == std::string::npos ? s.size() : fragmentStart;

    const size_t queryStart = s.find('?', begin);
    const size_t pathEnd = (queryStart == std::string::npos || queryStart > end)
                               ? end
                               : queryStart;

    // query = *( pchar / "/" / "?" )
    if (pathEnd < end && !isEncodedRange(s, pathEnd + 1, end, ":@/?")) {
        return false;
    }

    // fragment = *( pchar / "/" / "?" )
    if (end < s.size() && !isEncodedRange(s, end + 1, s.size(), ":@/?")) {
        return false;
    }

    size_t pathBegin = begin;
    if (pathEnd - begin >= 2 && s[begin] == '/' && s[begin + 1] == '/') {
        const size_t slash = s.find('/', begin + 2);
        const size_t authorityEnd =
            (slash == std::string::npos || slash > pathEnd) ? pathEnd : slash;
        if (!isAuthority(s, begin + 2, authorityEnd)) {
            return false;
        }
        pathBegin = authorityEnd;
    } else if (relative && pathBegin < pathEnd && s[pathBegin] != '/') {
        // path-noscheme: the first segment must not contain a colon
        const size_t slash = s.find('/', pathBegin);
        const size_t firstSegmentEnd =
            (slash == std::string::npos || slash > pathEnd) ? pathEnd : slash;
        const size_t colon = s.find(':', pathBegin);
        if (colon != std::string::npos && colon < firstSegmentEnd) {
            return false;
        }
    }

    // path segments consist of pchar = unreserved / pct-encoded / sub-delims
    // / ":" / "@", separated by "/"
    return isEncodedRange(s, pathBegin, pathEnd, ":@/");
}

} // namespace detail

/**
 * @brief  Check whether a string is a URI, as defined in RFC 3986, section 3
 *
 * A URI must have a scheme. Characters outside of US-ASCII are not permitted
 * and must be percent-encoded.
 *
 * @param  s  string to check
 *
 * @return \c true if \p s is a URI
 */
inline bool isUri(const std::string &s)
{
    // scheme = ALPHA *( ALPHA / DIGIT / "+" / "-" / "." )
    if (s.empty() || !detail::isAlpha(s[0])) {
        return false;
    }

    size_t i = 1;
    while (i < s.size() && (detail::isAlpha(s[i]) || detail::isDigit(s[i]) ||
                            s[i] == '+' || s[i] == '-' || s[i] == '.')) {
        ++i;
    }

    if (i >= s.size() || s[i] != ':') {
        return false;
    }

    return detail::isHierPartQueryFragment(s, i + 1, false);
}

/**
 * @brief  Check whether a string is a URI reference, as defined in RFC 3986,
 *         section 4.1
 *
 * A URI reference is either a URI or a relative reference.
 *
 * @param  s  string to check
 *
 * @return \c true if \p s is a URI reference
 */
inline bool isUriReference(const std::string &s)
{
    return isUri(s) || detail::isHierPartQueryFragment(s, 0, true);
}

} // namespace uri
} // namespace internal
} // namespace valijson
