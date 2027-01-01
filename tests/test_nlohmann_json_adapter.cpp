#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <limits>
#include <string>

#include <valijson/adapters/nlohmann_json_adapter.hpp>
#include <valijson/schema.hpp>
#include <valijson/schema_parser.hpp>
#include <valijson/validator.hpp>

class TestNlohmannJsonAdapter : public testing::Test
{

};

TEST_F(TestNlohmannJsonAdapter, FloatingPointIntegerRange)
{
    using valijson::adapters::NlohmannJsonAdapter;

    // The double immediately below 2^63 is representable as an int64_t.
    const double upperBound = -static_cast<double>(std::numeric_limits<int64_t>::min());
    const double largestInRange = std::nextafter(upperBound, 0.0);
    {
        const nlohmann::json value = largestInRange;
        NlohmannJsonAdapter adapter(value);
        int64_t result = 0;
        EXPECT_TRUE(adapter.asInteger(result));
        EXPECT_EQ(static_cast<int64_t>(largestInRange), result);
    }

    // -2^63 is exactly representable and is the inclusive lower bound.
    {
        const nlohmann::json value = static_cast<double>(std::numeric_limits<int64_t>::min());
        NlohmannJsonAdapter adapter(value);
        int64_t result = 0;
        EXPECT_TRUE(adapter.asInteger(result));
        EXPECT_EQ(std::numeric_limits<int64_t>::min(), result);
    }

    // INT64_MAX rounds up to 2^63 as a double, so this value must be rejected.
    {
        const nlohmann::json value = upperBound;
        NlohmannJsonAdapter adapter(value);
        int64_t result = 123;
        EXPECT_FALSE(adapter.asInteger(result));
        EXPECT_EQ(123, result);
    }
}

TEST_F(TestNlohmannJsonAdapter, BasicArrayIteration)
{
    const unsigned int numElements = 10;

    // Create a Json document that consists of an array of numbers
    nlohmann::json document;

    for (unsigned int i = 0; i < numElements; i++) {
        document.push_back(static_cast<double>(i));
    }

    // Ensure that wrapping the document preserves the array and does not allow
    // it to be cast to other types
    valijson::adapters::NlohmannJsonAdapter adapter(document);
#if VALIJSON_USE_EXCEPTIONS
    ASSERT_NO_THROW( adapter.getArray() );
    ASSERT_ANY_THROW( adapter.getBool() );
    ASSERT_ANY_THROW( adapter.getDouble() );
    ASSERT_ANY_THROW( adapter.getObject() );
    ASSERT_ANY_THROW( adapter.getString() );
#endif

    // Ensure that the array contains the expected number of elements
    EXPECT_EQ( numElements, adapter.getArray().size() );

    // Ensure that the elements are returned in the order they were inserted
    unsigned int expectedValue = 0;
    for (const valijson::adapters::NlohmannJsonAdapter value : adapter.getArray()) {
        ASSERT_TRUE( value.isNumber() );
        EXPECT_EQ( double(expectedValue), value.getDouble() );
        expectedValue++;
    }

    // Ensure that the correct number of elements were iterated over
    EXPECT_EQ(numElements, expectedValue);
}

TEST_F(TestNlohmannJsonAdapter, BasicObjectIteration)
{
    const unsigned int numElements = 10;

    // Create a DropBoxJson document that consists of an object that maps numeric
    // strings their corresponding numeric values
    nlohmann::json document;
    for (uint32_t i = 0; i < numElements; i++) {
        document[std::to_string(i)] = static_cast<double>(i);
    }

    // Ensure that wrapping the document preserves the object and does not
    // allow it to be cast to other types
    valijson::adapters::NlohmannJsonAdapter adapter(document);
#if VALIJSON_USE_EXCEPTIONS
    ASSERT_NO_THROW( adapter.getObject() );
    ASSERT_ANY_THROW( adapter.getArray() );
    ASSERT_ANY_THROW( adapter.getBool() );
    ASSERT_ANY_THROW( adapter.getDouble() );
    ASSERT_ANY_THROW( adapter.getString() );
#endif

    // Ensure that the object contains the expected number of members
    EXPECT_EQ( numElements, adapter.getObject().size() );

    // Ensure that the members are returned in the order they were inserted
    unsigned int expectedValue = 0;
    for (const valijson::adapters::NlohmannJsonAdapter::ObjectMember member : adapter.getObject()) {
        ASSERT_TRUE( member.second.isNumber() );
        EXPECT_EQ( std::to_string(expectedValue), member.first );
        EXPECT_EQ( double(expectedValue), member.second.getDouble() );
        expectedValue++;
    }

    // Ensure that the correct number of elements were iterated over
    EXPECT_EQ( numElements, expectedValue );
}

TEST_F(TestNlohmannJsonAdapter, NonFiniteValuesAreAcceptedAsNumbers)
{
    using namespace valijson;
    using namespace valijson::adapters;

    nlohmann::json schemaJson = {
        {"type", "object"},
        {"properties", {
            {"value", {{"type", "number"}}}
        }},
        {"required", nlohmann::json::array({"value"})}
    };

    Schema schema;
    SchemaParser parser;
    NlohmannJsonAdapter schemaAdapter(schemaJson);
    parser.populateSchema(schemaAdapter, schema);
    Validator validator(Validator::kStrongTypes);

    using Limits = std::numeric_limits<double>;
    for (const double input : {Limits::quiet_NaN(), Limits::infinity(), -Limits::infinity()}) {
        SCOPED_TRACE(input);
        const nlohmann::json document = {{"value", input}};
        EXPECT_TRUE(validator.validate(schema, NlohmannJsonAdapter(document), nullptr));

        double value = 0.0;
        ASSERT_TRUE(NlohmannJsonAdapter(document["value"]).getDouble(value));
        if (std::isnan(input)) {
            EXPECT_TRUE(std::isnan(value));
        } else {
            EXPECT_EQ(input, value);
        }
    }

    nlohmann::json docWithNull;
    docWithNull["value"] = nullptr;
    NlohmannJsonAdapter adapterNull(docWithNull);
    EXPECT_FALSE(validator.validate(schema, adapterNull, nullptr))
        << "Validation should fail for explicit null";

    nlohmann::json docWithFinite;
    docWithFinite["value"] = 42.5;
    NlohmannJsonAdapter adapterFinite(docWithFinite);
    EXPECT_TRUE(validator.validate(schema, adapterFinite, nullptr))
        << "Validation should pass for normal finite number";

    nlohmann::json docWithZero;
    docWithZero["value"] = 0.0;
    NlohmannJsonAdapter adapterZero(docWithZero);
    EXPECT_TRUE(validator.validate(schema, adapterZero, nullptr))
        << "Validation should pass for zero";

    nlohmann::json docWithLarge;
    docWithLarge["value"] = std::numeric_limits<double>::max();
    NlohmannJsonAdapter adapterLarge(docWithLarge);
    EXPECT_TRUE(validator.validate(schema, adapterLarge, nullptr))
        << "Validation should pass for very large but finite number";
}

TEST_F(TestNlohmannJsonAdapter, NonFiniteValuesAreRejectedAsNull)
{
    using namespace valijson;
    using namespace valijson::adapters;

    nlohmann::json schemaJson = {
        {"type", "object"},
        {"properties", {
            {"value", {{"type", "null"}}}
        }},
        {"required", nlohmann::json::array({"value"})}
    };

    Schema schema;
    SchemaParser parser;
    NlohmannJsonAdapter schemaAdapter(schemaJson);
    parser.populateSchema(schemaAdapter, schema);
    Validator validator(Validator::kStrongTypes);

    using Limits = std::numeric_limits<double>;
    for (const double input : {Limits::quiet_NaN(), Limits::infinity(), -Limits::infinity()}) {
        SCOPED_TRACE(input);
        const nlohmann::json document = {{"value", input}};
        EXPECT_FALSE(validator.validate(schema, NlohmannJsonAdapter(document), nullptr));

        const auto roundTripped = nlohmann::json::parse(document.dump());
        EXPECT_TRUE(validator.validate(schema, NlohmannJsonAdapter(roundTripped), nullptr));
    }

    nlohmann::json docWithNull;
    docWithNull["value"] = nullptr;
    EXPECT_TRUE(validator.validate(schema, NlohmannJsonAdapter(docWithNull), nullptr));
}

TEST_F(TestNlohmannJsonAdapter, UniqueItemsLargeArray)
{
    using namespace valijson;
    using namespace valijson::adapters;

    const nlohmann::json schemaJson = {
        {"type", "array"},
        {"uniqueItems", true}
    };
    Schema schema;
    SchemaParser parser;
    parser.populateSchema(NlohmannJsonAdapter(schemaJson), schema);
    Validator validator(Validator::kStrongTypes);

    // Distinct values sharing a long common prefix: pairwise comparison
    // of 20,000 such strings took tens of seconds before elements were
    // fingerprinted and sorted instead.
    const std::string prefix(64, 'a');
    nlohmann::json document = nlohmann::json::array();
    for (int i = 0; i < 20000; ++i) {
        document.push_back(prefix + std::to_string(i));
    }

    const auto start = std::chrono::steady_clock::now();
    EXPECT_TRUE(validator.validate(schema, NlohmannJsonAdapter(document), nullptr));
    const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::steady_clock::now() - start);
    EXPECT_LT(elapsed.count(), 5);

    // A duplicate of the first element at the end must still be found.
    document.push_back(prefix + "0");
    EXPECT_FALSE(validator.validate(schema, NlohmannJsonAdapter(document), nullptr));
}

TEST_F(TestNlohmannJsonAdapter, UniqueItemsEqualitySemantics)
{
    using namespace valijson;
    using namespace valijson::adapters;

    const nlohmann::json schemaJson = {
        {"type", "array"},
        {"uniqueItems", true}
    };
    Schema schema;
    SchemaParser parser;
    parser.populateSchema(NlohmannJsonAdapter(schemaJson), schema);
    Validator validator(Validator::kStrongTypes);

    // Numbers compare as doubles, object member order is ignored, and
    // embedded null bytes are significant.
    EXPECT_FALSE(validator.validate(schema,
            NlohmannJsonAdapter(nlohmann::json::array({1, 1.0})), nullptr));
    EXPECT_FALSE(validator.validate(schema,
            NlohmannJsonAdapter(nlohmann::json::array({-0.0, 0.0})), nullptr));
    EXPECT_TRUE(validator.validate(schema,
            NlohmannJsonAdapter(nlohmann::json::array({1, true})), nullptr));
    EXPECT_FALSE(validator.validate(schema, NlohmannJsonAdapter(
            nlohmann::json::parse(R"([{"a":1,"b":[1,2]},{"b":[1,2],"a":1}])")), nullptr));
    EXPECT_TRUE(validator.validate(schema, NlohmannJsonAdapter(nlohmann::json::array(
            {std::string("a\0b", 3), std::string("a\0c", 3)})), nullptr));
}

TEST_F(TestNlohmannJsonAdapter, UniqueItemsOversizedElementsFallBack)
{
    using namespace valijson;
    using namespace valijson::adapters;

    const nlohmann::json schemaJson = {
        {"type", "array"},
        {"uniqueItems", true}
    };
    Schema schema;
    SchemaParser parser;
    parser.populateSchema(NlohmannJsonAdapter(schemaJson), schema);
    Validator validator(Validator::kStrongTypes);

    // Large elements are digested rather than copied, and duplicates
    // among them must still be found.
    const std::string large(200 * 1024, 'x');
    const std::string otherLarge(200 * 1024, 'y');
    EXPECT_TRUE(validator.validate(schema, NlohmannJsonAdapter(
            nlohmann::json::array({large, otherLarge})), nullptr));
    EXPECT_FALSE(validator.validate(schema, NlohmannJsonAdapter(
            nlohmann::json::array({large, otherLarge, large})), nullptr));

    // A single element cannot be a duplicate and is not inspected.
    EXPECT_TRUE(validator.validate(schema, NlohmannJsonAdapter(
            nlohmann::json::array({large})), nullptr));
}


TEST_F(TestNlohmannJsonAdapter, UniqueItemsManyLargeStrings)
{
    using namespace valijson;
    using namespace valijson::adapters;

    const nlohmann::json schemaJson = {
        {"type", "array"},
        {"uniqueItems", true}
    };
    Schema schema;
    SchemaParser parser;
    parser.populateSchema(NlohmannJsonAdapter(schemaJson), schema);
    Validator validator(Validator::kStrongTypes);

    // Distinct large strings sharing a long common prefix: pairwise
    // comparison re-reads the shared prefix for every pair, while
    // digesting reads each string once.
    const std::string prefix(100 * 1024, 'x');
    nlohmann::json document = nlohmann::json::array();
    for (int i = 0; i < 200; ++i) {
        document.push_back(prefix + std::to_string(i));
    }

    const auto start = std::chrono::steady_clock::now();
    EXPECT_TRUE(validator.validate(schema, NlohmannJsonAdapter(document), nullptr));
    const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::steady_clock::now() - start);
    EXPECT_LT(elapsed.count(), 5);
}
