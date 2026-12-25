#include <locale>

#include <gtest/gtest.h>

#include <valijson/internal/double_parser.hpp>

namespace {

class CommaDecimalPoint: public std::numpunct<char>
{
protected:
    char do_decimal_point() const override
    {
        return ',';
    }
};

class GlobalLocaleGuard
{
public:
    explicit GlobalLocaleGuard(const std::locale &locale)
      : previous(std::locale::global(locale)) { }

    ~GlobalLocaleGuard()
    {
        std::locale::global(previous);
    }

private:
    const std::locale previous;
};

} // namespace

TEST(DoubleParser, ParsesCompleteFloatingPointStrings)
{
    double result = 0.0;
    EXPECT_TRUE(valijson::internal::parseDouble("-12.5e2", result));
    EXPECT_DOUBLE_EQ(-1250.0, result);

    EXPECT_FALSE(valijson::internal::parseDouble("", result));
    EXPECT_FALSE(valijson::internal::parseDouble("1.5suffix", result));
    EXPECT_FALSE(valijson::internal::parseDouble(" 1.5", result));
    EXPECT_FALSE(valijson::internal::parseDouble("1.5 ", result));
}

TEST(DoubleParser, ParsesDecimalNumbers)
{
    double result = 0.0;
    EXPECT_TRUE(valijson::internal::parseDouble(".5", result));
    EXPECT_DOUBLE_EQ(0.5, result);
    EXPECT_TRUE(valijson::internal::parseDouble("5.", result));
    EXPECT_DOUBLE_EQ(5.0, result);
    EXPECT_TRUE(valijson::internal::parseDouble("00012", result));
    EXPECT_DOUBLE_EQ(12.0, result);
    EXPECT_TRUE(valijson::internal::parseDouble("1E+5", result));
    EXPECT_DOUBLE_EQ(100000.0, result);
    EXPECT_TRUE(valijson::internal::parseDouble("0e-400", result));
    EXPECT_DOUBLE_EQ(0.0, result);

    EXPECT_FALSE(valijson::internal::parseDouble("-", result));
    EXPECT_FALSE(valijson::internal::parseDouble(".", result));
    EXPECT_FALSE(valijson::internal::parseDouble("1e", result));
    EXPECT_FALSE(valijson::internal::parseDouble("1e+", result));
    EXPECT_FALSE(valijson::internal::parseDouble("--1", result));
}

// Numbers that only some implementations of parseDouble() accepted
TEST(DoubleParser, RejectsNumbersThatAreNotPortable)
{
    double result = 0.0;
    EXPECT_FALSE(valijson::internal::parseDouble("+1", result));
    EXPECT_FALSE(valijson::internal::parseDouble("inf", result));
    EXPECT_FALSE(valijson::internal::parseDouble("-infinity", result));
    EXPECT_FALSE(valijson::internal::parseDouble("nan", result));
    EXPECT_FALSE(valijson::internal::parseDouble("0x1p3", result));
    EXPECT_FALSE(valijson::internal::parseDouble("1e400", result));
    EXPECT_FALSE(valijson::internal::parseDouble("1e-400", result));
}

TEST(DoubleParser, IsIndependentOfGlobalLocale)
{
    const std::locale commaLocale(
            std::locale::classic(), new CommaDecimalPoint);
    const GlobalLocaleGuard guard(commaLocale);

    double result = 0.0;
    EXPECT_TRUE(valijson::internal::parseDouble("1.5", result));
    EXPECT_DOUBLE_EQ(1.5, result);
    EXPECT_FALSE(valijson::internal::parseDouble("1,5", result));
}
