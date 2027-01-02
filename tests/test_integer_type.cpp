#include <limits>
#include <string>

#include <gtest/gtest.h>

#include <valijson/adapters/rapidjson_adapter.hpp>
#include <valijson/schema.hpp>
#include <valijson/schema_parser.hpp>
#include <valijson/validator.hpp>

using valijson::adapters::RapidJsonAdapter;
using valijson::Schema;
using valijson::SchemaParser;
using valijson::Validator;

class TestIntegerType : public ::testing::Test
{
protected:

    /**
     * @brief  Validate a JSON document against '{"type": "integer"}'
     *
     * @param  parser     parser to parse the schema with
     * @param  json       document to validate
     * @param  validator  validator to validate the document with
     */
    static bool validate(SchemaParser &parser, const std::string &json,
            Validator validator = Validator())
    {
        rapidjson::Document schemaDocument;
        schemaDocument.Parse(R"({"type": "integer"})");
        Schema schema;
        parser.populateSchema(RapidJsonAdapter(schemaDocument), schema);

        rapidjson::Document document;
        document.Parse(json.c_str());
        return validator.validate(schema, RapidJsonAdapter(document), nullptr);
    }
};

TEST_F(TestIntegerType, Draft4DoesNotAcceptZeroFractionalPart)
{
    SchemaParser parser(SchemaParser::kDraft4);
    EXPECT_FALSE(parser.getIntegralNumbersAreIntegers());
    EXPECT_TRUE(validate(parser, "1"));
    EXPECT_FALSE(validate(parser, "1.0"));
    EXPECT_FALSE(validate(parser, "1.5"));

    // Weak types accept 1.0 regardless of the setting
    EXPECT_TRUE(validate(parser, "1.0", Validator(Validator::kWeakTypes)));
}

TEST_F(TestIntegerType, Draft4AcceptsZeroFractionalPartWhenEnabled)
{
    SchemaParser parser(SchemaParser::kDraft4);
    parser.setIntegralNumbersAreIntegers(true);
    EXPECT_TRUE(parser.getIntegralNumbersAreIntegers());
    EXPECT_TRUE(validate(parser, "1"));
    EXPECT_TRUE(validate(parser, "1.0"));
    EXPECT_FALSE(validate(parser, "1.5"));
}

TEST_F(TestIntegerType, Draft3DoesNotAcceptZeroFractionalPart)
{
    SchemaParser parser(SchemaParser::kDraft3);
    EXPECT_FALSE(parser.getIntegralNumbersAreIntegers());
    EXPECT_FALSE(validate(parser, "1.0"));

    parser.setIntegralNumbersAreIntegers(true);
    EXPECT_TRUE(validate(parser, "1.0"));
}

TEST_F(TestIntegerType, Draft6AcceptsZeroFractionalPart)
{
    SchemaParser parser(SchemaParser::kDraft6);
    EXPECT_TRUE(parser.getIntegralNumbersAreIntegers());
    EXPECT_TRUE(validate(parser, "1.0"));
    EXPECT_FALSE(validate(parser, "1.5"));
}

TEST_F(TestIntegerType, Draft7AcceptsZeroFractionalPart)
{
    SchemaParser parser(SchemaParser::kDraft7);
    EXPECT_TRUE(parser.getIntegralNumbersAreIntegers());
    EXPECT_TRUE(validate(parser, "1.0"));
    EXPECT_FALSE(validate(parser, "1.5"));
}

TEST_F(TestIntegerType, MultipleOfAtInt64UpperBound)
{
    // 2^63 is one past INT64_MAX, but INT64_MAX rounds up to 2^63 when
    // converted to double. The multipleOf check must handle this value
    // without casting it to int64_t, which would be undefined behaviour.
    rapidjson::Document schemaDocument;
    schemaDocument.Parse(R"({"multipleOf": 2})");
    Schema schema;
    SchemaParser parser;
    parser.populateSchema(RapidJsonAdapter(schemaDocument), schema);

    rapidjson::Document document;
    document.Parse("9223372036854775808.0");
    ASSERT_TRUE(document.IsDouble());
    EXPECT_TRUE(Validator().validate(schema, RapidJsonAdapter(document), nullptr));

    document.Parse("9223372036854775808.0");
    rapidjson::Document oddSchemaDocument;
    oddSchemaDocument.Parse(R"({"multipleOf": 3})");
    Schema oddSchema;
    parser.populateSchema(RapidJsonAdapter(oddSchemaDocument), oddSchema);
    EXPECT_FALSE(Validator().validate(oddSchema, RapidJsonAdapter(document), nullptr));

    // 3 * 2^64 is above the unsigned 64-bit range too.
    document.SetDouble(0x1.8p65);
    EXPECT_TRUE(Validator().validate(oddSchema, RapidJsonAdapter(document), nullptr));
    document.SetDouble(-0x1.8p65);
    EXPECT_TRUE(Validator().validate(oddSchema, RapidJsonAdapter(document), nullptr));
}

TEST_F(TestIntegerType, MultipleOfKeepsLargeIntegerDivisorExact)
{
    rapidjson::Document schemaDocument;
    schemaDocument.Parse(R"({"multipleOf": 9007199254740993})");
    ASSERT_TRUE(schemaDocument["multipleOf"].IsInt64());
    ASSERT_EQ(9007199254740993LL, schemaDocument["multipleOf"].GetInt64());
    Schema schema;
    SchemaParser parser;
    parser.populateSchema(RapidJsonAdapter(schemaDocument), schema);

    rapidjson::Document document;
    document.Parse("9223372036854775808.0");
    ASSERT_TRUE(document.IsDouble());

    // 2^63 is divisible by 2^53, but not by 2^53 + 1.
    EXPECT_FALSE(Validator().validate(schema, RapidJsonAdapter(document), nullptr));

    schemaDocument["multipleOf"].SetInt64(9007199254740992LL);
    Schema powerOfTwoSchema;
    parser.populateSchema(RapidJsonAdapter(schemaDocument), powerOfTwoSchema);
    EXPECT_TRUE(Validator().validate(powerOfTwoSchema, RapidJsonAdapter(document), nullptr));
}

TEST_F(TestIntegerType, LargeIntegersAreComparedExactly)
{
    const struct {
        const char *schema;
        const char *valid;
        const char *invalid;
    } cases[] = {
        {R"({"const": 1234567890123456789})", "1234567890123456789", "1234567890123456790"},
        {R"({"enum": [1234567890123456789]})", "1234567890123456789", "1234567890123456700"},
        {R"({"maximum": 9007199254740992})", "9007199254740992", "9007199254740993"},
        {R"({"minimum": 9007199254740993})", "9007199254740993", "9007199254740992"},
        {R"({"exclusiveMaximum": 9007199254740993})", "9007199254740992", "9007199254740993"},
        {R"({"exclusiveMinimum": 9007199254740992})", "9007199254740993", "9007199254740992"},

        // INT64_MAX rounds up to 2^63 when converted to double
        {R"({"maximum": 9223372036854775807})", "9223372036854775807", "9223372036854775808.0"},
        {R"({"minimum": 9223372036854775808.0})", "9223372036854775808.0", "9223372036854775807"},
        {R"({"const": 9223372036854775808.0})", "9223372036854775808.0", "9223372036854775807"},

        // Integers and doubles with the same value are still equal
        {R"({"const": 1})", "1.0", "1.5"},
        {R"({"const": 0})", "-0.0", "0.5"},
        {R"({"const": -9223372036854775808})", "-9223372036854775808.0", "-9223372036854775807"},
        {R"({"maximum": 1.5})", "1", "2"},
        {R"({"minimum": -1.5})", "-1", "-2"},
    };

    Validator strong(Validator::kStrongTypes);
    Validator weak(Validator::kWeakTypes);
    for (const auto &testCase : cases) {
        SCOPED_TRACE(testCase.schema);
        rapidjson::Document schemaDocument;
        schemaDocument.Parse(testCase.schema);
        ASSERT_FALSE(schemaDocument.HasParseError());
        Schema schema;
        SchemaParser().populateSchema(RapidJsonAdapter(schemaDocument), schema);

        rapidjson::Document document;
        const RapidJsonAdapter target(document);
        document.Parse(testCase.valid);
        EXPECT_TRUE(strong.validate(schema, target, nullptr));
        EXPECT_TRUE(weak.validate(schema, target, nullptr));

        document.Parse(testCase.invalid);
        EXPECT_FALSE(strong.validate(schema, target, nullptr));
        EXPECT_FALSE(weak.validate(schema, target, nullptr));

        // Weak types also read numbers from strings
        document.SetString(testCase.valid, document.GetAllocator());
        EXPECT_TRUE(weak.validate(schema, target, nullptr));
        document.SetString(testCase.invalid, document.GetAllocator());
        EXPECT_FALSE(weak.validate(schema, target, nullptr));
    }
}

TEST_F(TestIntegerType, LargeIntegerLimitsAreReportedExactly)
{
    rapidjson::Document schemaDocument;
    schemaDocument.Parse(R"({"minimum": 9007199254740993})");
    Schema schema;
    SchemaParser().populateSchema(RapidJsonAdapter(schemaDocument), schema);

    rapidjson::Document document;
    document.Parse("9007199254740992");
    valijson::ValidationResults results;
    EXPECT_FALSE(Validator().validate(schema, RapidJsonAdapter(document), &results));

    valijson::ValidationResults::Error error;
    ASSERT_TRUE(results.popError(error));
    EXPECT_EQ("Expected number greater than or equal to 9007199254740993", error.description);
}

TEST_F(TestIntegerType, StrictNumbersRequireFiniteValues)
{
    rapidjson::Document schemaDocument;
    schemaDocument.Parse(R"({"type": "number"})");
    Schema schema;
    SchemaParser().populateSchema(RapidJsonAdapter(schemaDocument), schema);

    Validator defaultValidator;
    Validator permissive(Validator::kStrongTypes, Validator::kStrictDateTime,
                         Validator::kPermissiveNumbers);
    Validator strict(Validator::kStrongTypes, Validator::kStrictDateTime,
                     Validator::kStrictNumbers);
    Validator weakStrict(Validator::kWeakTypes, Validator::kStrictDateTime,
                         Validator::kStrictNumbers);
    rapidjson::Document document;
    const RapidJsonAdapter target(document);
    using Limits = std::numeric_limits<double>;

    for (const double value : {Limits::quiet_NaN(), Limits::infinity(), -Limits::infinity()}) {
        document.SetDouble(value);
        EXPECT_TRUE(defaultValidator.validate(schema, target, nullptr));
        EXPECT_TRUE(permissive.validate(schema, target, nullptr));
        EXPECT_FALSE(strict.validate(schema, target, nullptr));
        EXPECT_FALSE(weakStrict.validate(schema, target, nullptr));
    }

    document.SetDouble(Limits::max());
    EXPECT_TRUE(strict.validate(schema, target, nullptr));
    document.SetInt(42);
    EXPECT_TRUE(strict.validate(schema, target, nullptr));
    document.SetString("2.5");
    EXPECT_FALSE(strict.validate(schema, target, nullptr));
    EXPECT_TRUE(weakStrict.validate(schema, target, nullptr));
}

TEST_F(TestIntegerType, StrictNumbersApplyToNestedTypes)
{
    rapidjson::Document document;
    document.Parse(R"({"values": [0]})");
    document["values"][0].SetDouble(std::numeric_limits<double>::quiet_NaN());
    const RapidJsonAdapter target(document);
    Validator permissive;
    Validator strict(Validator::kStrongTypes, Validator::kStrictDateTime,
                     Validator::kStrictNumbers);

    for (const char *json : {
             R"({"properties":{"values":{"items":[{"type":["number","null"]}]}}})",
             R"({"patternProperties":{"^values$":{"contains":{"type":"number"}}}})",
         }) {
        SCOPED_TRACE(json);
        rapidjson::Document schemaDocument;
        schemaDocument.Parse(json);
        ASSERT_FALSE(schemaDocument.HasParseError());
        Schema schema;
        SchemaParser().populateSchema(RapidJsonAdapter(schemaDocument), schema);

        EXPECT_TRUE(permissive.validate(schema, target, nullptr));
        EXPECT_FALSE(strict.validate(schema, target, nullptr));
        valijson::ValidationResults results;
        EXPECT_FALSE(strict.validate(schema, target, &results));
        EXPECT_GT(results.numErrors(), 0u);
    }
}

TEST_F(TestIntegerType, NumberModeControlsNonFiniteValuesAtBounds)
{
    const struct {
        const char *keyword;
        bool isMinimum;
        bool acceptsEqual;
    } bounds[] = {
        {"minimum", true, true},
        {"maximum", false, true},
        {"exclusiveMinimum", true, false},
        {"exclusiveMaximum", false, false},
    };

    Validator permissive;
    Validator strict(Validator::kStrongTypes, Validator::kStrictDateTime,
                     Validator::kStrictNumbers);
    rapidjson::Document document;
    const RapidJsonAdapter target(document);
    using Limits = std::numeric_limits<double>;
    for (const auto &bound : bounds) {
        SCOPED_TRACE(bound.keyword);
        rapidjson::Document schemaDocument;
        schemaDocument.Parse((std::string("{\"") + bound.keyword + "\":0}").c_str());
        ASSERT_FALSE(schemaDocument.HasParseError());
        Schema schema;
        SchemaParser().populateSchema(RapidJsonAdapter(schemaDocument), schema);

        document.SetDouble(Limits::quiet_NaN());
        valijson::ValidationResults results;
        EXPECT_FALSE(permissive.validate(schema, target, &results));
        EXPECT_EQ(results.numErrors(), 1u);
        EXPECT_TRUE(strict.validate(schema, target, nullptr));

        document.SetDouble(Limits::infinity());
        EXPECT_EQ(bound.isMinimum, permissive.validate(schema, target, nullptr));
        EXPECT_TRUE(strict.validate(schema, target, nullptr));
        document.SetDouble(-Limits::infinity());
        EXPECT_EQ(!bound.isMinimum, permissive.validate(schema, target, nullptr));
        EXPECT_TRUE(strict.validate(schema, target, nullptr));

        document.SetInt(0);
        EXPECT_EQ(bound.acceptsEqual, permissive.validate(schema, target, nullptr));
        EXPECT_EQ(bound.acceptsEqual, strict.validate(schema, target, nullptr));
    }
}
