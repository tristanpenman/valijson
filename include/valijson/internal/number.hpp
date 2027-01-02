#pragma once

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>

namespace valijson {
namespace internal {

/**
 * @brief  A JSON number that can be compared without losing integer precision
 *
 * A double cannot represent every integer above 2^53, so integers must not be
 * converted to double in order to compare them. This class stores a number as
 * an int64_t whenever its value is an integer in that range, including when it
 * was given as a double, such as 1.0. Any other number is stored as a double.
 *
 * As with doubles, comparisons that involve NaN are always false.
 */
class Number
{
public:
    explicit Number(int64_t value)
      : m_isInteger(true),
        m_integer(value),
        m_double(static_cast<double>(value)) { }

    explicit Number(double value)
      : m_isInteger(false),
        m_integer(0),
        m_double(value)
    {
        if (value >= -int64UpperBound() && value < int64UpperBound() &&
                std::trunc(value) == value) {
            m_isInteger = true;
            m_integer = static_cast<int64_t>(value);
        }
    }

    bool isInteger() const
    {
        return m_isInteger;
    }

    /// Returns the exact value if isInteger() is true, or zero otherwise
    int64_t getInteger() const
    {
        return m_integer;
    }

    /// Returns the value as a double, which may have been rounded
    double getDouble() const
    {
        return m_double;
    }

    bool operator==(const Number &other) const
    {
        if (m_isInteger != other.m_isInteger) {
            return false;
        }

        return m_isInteger ? m_integer == other.m_integer : m_double == other.m_double;
    }

    bool operator<(const Number &other) const
    {
        if (m_isInteger && other.m_isInteger) {
            return m_integer < other.m_integer;
        }

        // INT64_MAX rounds up to 2^63 when converted to double, but it is less
        // than any double from 2^63 upwards. In all other cases, rounding the
        // integer does not change its order relative to a number that is not
        // an integer, or that is outside the range of int64_t.
        if (m_isInteger && other.m_double >= int64UpperBound()) {
            return true;
        }

        return m_double < other.m_double;
    }

    /// Formats the value as std::to_string(double) does, unless the value is
    /// an integer that would be rounded
    std::string toString() const
    {
        if (m_isInteger && !(Number(m_double) == *this)) {
            return std::to_string(m_integer);
        }

        return std::to_string(m_double);
    }

private:
    /// 2^63, which is one past INT64_MAX, and can be represented exactly
    static double int64UpperBound()
    {
        return -static_cast<double>(std::numeric_limits<int64_t>::min());
    }

    bool m_isInteger;
    int64_t m_integer;
    double m_double;
};

/**
 * @brief   Read a number from an adapter, without rounding integers
 *
 * This succeeds for the same values as asDouble(), so strings that contain a
 * number are converted. Integers that do not fit in an int64_t are read as
 * doubles, if the adapter supports that.
 *
 * @param   value   Adapter to read from
 * @param   result  Number to assign the value to
 *
 * @returns  true if the value could be read, false otherwise
 */
template<typename AdapterType>
bool readNumber(const AdapterType &value, Number &result)
{
    int64_t i = 0;
    if (value.isInteger() && value.getInteger(i)) {
        result = Number(i);
        return true;
    }

    double d = 0.0;
    if (!value.asDouble(d)) {
        return false;
    }

    if (value.isString() && value.asInteger(i)) {
        result = Number(i);
    } else {
        result = Number(d);
    }

    return true;
}

}  // namespace internal
}  // namespace valijson
