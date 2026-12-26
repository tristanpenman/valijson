#include <arpa/inet.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <stdexcept>
#include <string>

#include <valijson/adapters/rapidjson_adapter.hpp>
#include <valijson/internal/date_time.hpp>
#include <valijson/internal/hostname.hpp>
#include <valijson/internal/ip_address.hpp>
#include <valijson/internal/json_pointer.hpp>

/**
 * Checks the validators of string formats and the resolution of JSON Pointers.
 *
 * Besides looking for crashes, it compares the validators with independent
 * implementations, such as inet_pton() for IP addresses and timegm() for
 * dates, and checks properties that relate the validators to each other.
 */

namespace {

using namespace valijson::internal;

void check(bool condition, int line)
{
    if (!condition) {
        std::fprintf(stderr, "Check on line %d failed\n", line);
        std::abort();
    }
}

#define CHECK(condition) check((condition), __LINE__)

bool isDigits(const std::string &s)
{
    return !s.empty() && s.find_first_not_of("0123456789") == std::string::npos;
}

/// Whether a date exists, according to timegm()
bool isDateByTimegm(const std::string &s)
{
    if (s.size() != 10 || s[4] != '-' || s[7] != '-' ||
            !isDigits(s.substr(0, 4)) || !isDigits(s.substr(5, 2)) ||
            !isDigits(s.substr(8, 2))) {
        return false;
    }

    // Shift the year by a multiple of 400, so that it is not before 1900
    // and the leap years do not change
    std::tm tm = {};
    tm.tm_year = std::stoi(s.substr(0, 4)) + 2000 - 1900;
    tm.tm_mon = std::stoi(s.substr(5, 2)) - 1;
    tm.tm_mday = std::stoi(s.substr(8, 2));
    const std::tm expected = tm;
    if (tm.tm_mon < 0 || tm.tm_mon > 11 || tm.tm_mday < 1) {
        return false;
    }

    const std::time_t time = timegm(&tm);
    std::tm actual = {};
    gmtime_r(&time, &actual);
    return actual.tm_year == expected.tm_year && actual.tm_mon == expected.tm_mon &&
            actual.tm_mday == expected.tm_mday;
}

/// Removes leading zeros from each part of what may be a dotted quad
std::string removeLeadingZeros(const std::string &s)
{
    std::string result;
    size_t begin = 0;
    while (true) {
        size_t end = s.find('.', begin);
        if (end == std::string::npos) {
            end = s.size();
        }
        const std::string part = s.substr(begin, end - begin);
        const size_t nonZero = part.find_first_not_of('0');
        if (part.size() > 1 && part.size() <= 3 && isDigits(part)) {
            result += nonZero == std::string::npos ? "0" : part.substr(nonZero);
        } else {
            result += part;
        }
        if (end == s.size()) {
            return result;
        }
        result += '.';
        begin = end + 1;
    }
}

bool isIpByInetPton(int family, const std::string &s)
{
    unsigned char address[16];
    return inet_pton(family, s.c_str(), address) == 1;
}

/// Decodes the reference tokens of a JSON Pointer
std::string decodeToken(const std::string &token)
{
    std::string result;
    for (size_t i = 0; i < token.size(); ++i) {
        if (token[i] == '~') {
            result += token[++i] == '0' ? '~' : '/';
        } else {
            result += token[i];
        }
    }

    return result;
}

void checkJsonPointer(const std::string &s)
{
    // A JSON Pointer is empty, or each reference token starts with '/', and
    // '~' is only followed by '0' or '1'
    bool expected = s.empty() || s[0] == '/';
    for (size_t i = 0; expected && i < s.size(); ++i) {
        if (s[i] == '~') {
            expected = i + 1 < s.size() && (s[i + 1] == '0' || s[i + 1] == '1');
        }
    }
    CHECK(json_pointer::isJsonPointer(s) == expected);

    // A relative JSON Pointer is a non-negative integer without leading zeros,
    // followed by '#' or a JSON Pointer
    const size_t digits = s.find_first_not_of("0123456789");
    const std::string prefix = s.substr(0, digits);
    const std::string remainder = digits == std::string::npos ? "" : s.substr(digits);
    CHECK(json_pointer::isRelativeJsonPointer(s) ==
            (!prefix.empty() && (prefix.size() == 1 || prefix[0] != '0') &&
             (remainder == "#" || json_pointer::isJsonPointer(remainder))));

    // Resolve the pointer against a document that contains it, as nested
    // objects that end in a string. Characters in reference tokens are also
    // %-decoded, so leave out pointers with '%'.
    if (!expected || s.empty() || s.find('%') != std::string::npos || s.size() > 256) {
        return;
    }

    rapidjson::Document document;
    rapidjson::Value *node = &document;
    document.SetObject();
    for (size_t begin = 1; begin <= s.size();) {
        size_t end = s.find('/', begin);
        if (end == std::string::npos) {
            end = s.size();
        }
        const std::string token = decodeToken(s.substr(begin, end - begin));
        rapidjson::Value name(token.data(), static_cast<rapidjson::SizeType>(token.size()),
                document.GetAllocator());
        rapidjson::Value child;
        if (end == s.size()) {
            child.SetString("leaf");
        } else {
            child.SetObject();
        }
        node->AddMember(name, child, document.GetAllocator());
        node = &(node->MemberEnd() - 1)->value;
        begin = end + 1;
    }

    const valijson::adapters::RapidJsonAdapter root(document);
    const valijson::adapters::RapidJsonAdapter leaf =
            json_pointer::resolveJsonPointerStrict(root, s);
    CHECK(leaf.isString() && leaf.asString() == "leaf");
}

/// Whether a string starts with a time of day in the ranges of RFC 3339
bool hasTimeOfDayInRange(const std::string &s)
{
    if (s.size() < 8 || s[2] != ':' || s[5] != ':' || !isDigits(s.substr(0, 2)) ||
            !isDigits(s.substr(3, 2)) || !isDigits(s.substr(6, 2))) {
        return false;
    }

    return std::stoi(s.substr(0, 2)) <= 23 && std::stoi(s.substr(3, 2)) <= 59 &&
            std::stoi(s.substr(6, 2)) <= 60;
}

void checkDateTime(const std::string &s)
{
    // A leap second is only valid at the end of a day in UTC
    if (isTime(s, false)) {
        CHECK(hasTimeOfDayInRange(s));
        if (s.compare(6, 2, "60") == 0 && (s.back() == 'Z' || s.back() == 'z' ||
                s.size() == 8 || s.compare(s.size() - 6, 6, "+00:00") == 0 ||
                s.compare(s.size() - 6, 6, "-00:00") == 0)) {
            CHECK(s.compare(0, 5, "23:59") == 0);
        }
    }

    CHECK(isDate(s) == isDateByTimegm(s));

    for (const bool strict : {false, true}) {
        // A date-time is a date and a time, separated by 'T'
        CHECK(isDateTime(s, strict) ==
                (s.size() > 11 && isDate(s.substr(0, 10)) &&
                 (s[10] == 'T' || s[10] == 't') && isTime(s.substr(11), strict)));
    }

    // Permissive mode accepts everything that strict mode does
    CHECK(!isTime(s, true) || isTime(s, false));
    CHECK(!isDateTime(s, true) || isDateTime(s, false));

    // Permissive mode only adds times without an offset
    if (isTime(s, false) && !isTime(s, true)) {
        CHECK(isTime(s + "Z", true));
    }
}

void checkIpAddresses(const std::string &s)
{
    const bool hasNull = s.find('\0') != std::string::npos;

    const bool strictIpv4 = isIpv4DottedQuad(s, 0, s.size(), false);
    const bool ipv4 = isIpv4DottedQuad(s, 0, s.size());
    CHECK(!strictIpv4 || ipv4);
    if (!hasNull) {
        CHECK(strictIpv4 == isIpByInetPton(AF_INET, s));
        CHECK(ipv4 == (s.find_first_not_of("0123456789.") == std::string::npos &&
                isIpByInetPton(AF_INET, removeLeadingZeros(s))));
        CHECK(isIpv6Address(s) == isIpByInetPton(AF_INET6, s));
    } else {
        CHECK(!ipv4 && !isIpv6Address(s));
    }

    // An IPv4 address can be embedded in an IPv6 address
    const bool embedded = isIpv6Address("::ffff:" + s);
    CHECK(!strictIpv4 || embedded);
    if (s.find(':') == std::string::npos && s.find('.') != std::string::npos) {
        CHECK(strictIpv4 == embedded);
    }
}

void checkHostname(const std::string &s)
{
    bool expected = !s.empty() && s.size() <= 255;
    for (size_t begin = 0; expected && begin <= s.size();) {
        size_t end = s.find('.', begin);
        if (end == std::string::npos) {
            end = s.size();
        }
        const std::string label = s.substr(begin, end - begin);
        expected = !label.empty() && label.size() <= 63 && label.front() != '-' &&
                label.back() != '-' &&
                label.find_first_not_of("abcdefghijklmnopqrstuvwxyz"
                        "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-") == std::string::npos;
        begin = end + 1;
    }
    CHECK(isHostname(s) == expected);
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    const std::string s(reinterpret_cast<const char *>(data), size);

    checkDateTime(s);
    checkIpAddresses(s);
    checkHostname(s);
    checkJsonPointer(s);

    // Resolving a JSON Pointer in any document must not fail other than by
    // reporting an error
    rapidjson::Document document;
    document.Parse(R"({"a": [0, {"b": [1, 2]}, {"": {"~/%": null}}], "": [[]], "1": {}})");
    const valijson::adapters::RapidJsonAdapter root(document);
    for (const bool strict : {false, true}) {
        try {
            if (strict) {
                json_pointer::resolveJsonPointerStrict(root, s);
            } else {
                json_pointer::resolveJsonPointer(root, s);
            }
        } catch (const std::runtime_error &) {
        }
    }

    return 0;
}
