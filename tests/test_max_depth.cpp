#include <string>

#include <gtest/gtest.h>

#include <valijson/adapters/rapidjson_adapter.hpp>
#include <valijson/schema.hpp>
#include <valijson/schema_parser.hpp>
#include <valijson/validation_results.hpp>
#include <valijson/validator.hpp>

using valijson::Schema;
using valijson::SchemaParser;
using valijson::ValidationResults;
using valijson::Validator;
using valijson::adapters::RapidJsonAdapter;

namespace {

/// Deep enough to overflow the stack if the nesting depth is not limited
const size_t kVeryDeep = 200000;

std::string repeat(const std::string &s, size_t count)
{
    std::string result;
    result.reserve(s.size() * count);
    for (size_t i = 0; i < count; ++i) {
        result += s;
    }
    return result;
}

/// Returns a value nested in the given number of arrays
std::string nestedArrays(size_t depth, const std::string &value = "1")
{
    return repeat("[", depth) + value + repeat("]", depth);
}

/// Returns a value nested in the given number of objects
std::string nestedObjects(size_t depth, const std::string &value = "1")
{
    return repeat("{\"a\":", depth) + value + repeat("}", depth);
}

bool validate(Validator &validator, const std::string &schemaJson,
              const std::string &targetJson, ValidationResults *results = nullptr)
{
    rapidjson::Document schemaDocument;
    schemaDocument.Parse(schemaJson.c_str());
    EXPECT_FALSE( schemaDocument.HasParseError() );

    Schema schema;
    SchemaParser schemaParser;
    schemaParser.populateSchema(RapidJsonAdapter(schemaDocument), schema);

    // The default parser is recursive, and would overflow the stack itself
    rapidjson::Document targetDocument;
    targetDocument.Parse<rapidjson::kParseIterativeFlag>(targetJson.c_str());
    EXPECT_FALSE( targetDocument.HasParseError() );

    return validator.validate(schema, RapidJsonAdapter(targetDocument), results);
}

/// Checks that a value is accepted at the limit, and rejected beyond it, with
/// and without results
void checkLimit(const std::string &schemaJson, const std::string &atLimit,
                const std::string &beyondLimit, size_t maxDepth)
{
    SCOPED_TRACE(schemaJson);

    Validator validator;
    validator.setMaxDepth(maxDepth);

    ValidationResults results;
    EXPECT_TRUE( validate(validator, schemaJson, atLimit) );
    EXPECT_TRUE( validate(validator, schemaJson, atLimit, &results) );
    EXPECT_EQ( size_t(0), results.numErrors() );

    EXPECT_FALSE( validate(validator, schemaJson, beyondLimit) );
    EXPECT_FALSE( validate(validator, schemaJson, beyondLimit, &results) );

    ValidationResults::Error error;
    while (results.popError(error)) { }
    EXPECT_EQ( "Value exceeds the maximum nesting depth of " +
            std::to_string(maxDepth) + ".", error.description );
}

}  // end anonymous namespace

TEST(TestMaxDepth, LimitAppliesToArrays)
{
    for (const char *schema : {
            R"({"items": {"$ref": "#"}})",
            R"({"items": [{"$ref": "#"}]})",
            R"({"items": [], "additionalItems": {"$ref": "#"}})"}) {
        checkLimit(schema, nestedArrays(5), nestedArrays(6), 5);
    }
}

TEST(TestMaxDepth, LimitAppliesToObjects)
{
    for (const char *schema : {
            R"({"properties": {"a": {"$ref": "#"}}})",
            R"({"patternProperties": {"^a$": {"$ref": "#"}}})",
            R"({"additionalProperties": {"$ref": "#"}})"}) {
        checkLimit(schema, nestedObjects(5), nestedObjects(6), 5);
    }
}

TEST(TestMaxDepth, SubschemasForTheSameValueDoNotCount)
{
    checkLimit(R"({"allOf": [{"anyOf": [{"oneOf": [{"items": {"$ref": "#"}}]}]}]})",
            nestedArrays(5), nestedArrays(6), 5);
}

TEST(TestMaxDepth, FailureIsNotHiddenByOtherConstraints)
{
    // Each of these accepts a value for which a subschema fails to validate
    for (const char *schema : {
            R"({"not": {"items": {"items": {"type": "array", "items": {}}}}})",
            R"({"if": {"items": {"items": {"type": "array", "items": {}}}}})",
            R"({"anyOf": [{"items": {"items": {"type": "array", "items": {}}}}, {"type": "array"}]})"}) {
        checkLimit(schema, nestedArrays(2), nestedArrays(3), 2);
    }

    checkLimit(R"({"contains": {"items": {"type": "integer"}}})",
            "[1, 2]", "[[1], 2]", 1);
}

TEST(TestMaxDepth, LimitAppliesToUniqueItems)
{
    const std::string schema = R"({"uniqueItems": true})";

    // Only elements that are nested too deeply to be fingerprinted are
    // compared recursively, and need to be limited
    const size_t maxDepth = 200;
    checkLimit(schema,
            "[" + nestedArrays(maxDepth - 1, "1") + "," + nestedArrays(maxDepth - 1, "2") + "]",
            "[" + nestedArrays(maxDepth, "1") + "," + nestedArrays(maxDepth, "2") + "]",
            maxDepth);
    checkLimit(schema,
            "[" + nestedObjects(maxDepth - 1, "1") + "," + nestedObjects(maxDepth - 1, "2") + "]",
            "[" + nestedObjects(maxDepth, "1") + "," + nestedObjects(maxDepth, "2") + "]",
            maxDepth);
}

TEST(TestMaxDepth, ReportsPathOfFirstValueBeyondLimit)
{
    Validator validator;
    validator.setMaxDepth(2);

    ValidationResults results;
    EXPECT_FALSE( validate(validator, R"({"additionalProperties": {"$ref": "#"}})",
            R"({"a": 1, "b": {"c": {"d": 1}}, "e": {"f": {"g": 1}}})", &results) );

    ValidationResults::Error error;
    while (results.popError(error)) { }
    EXPECT_EQ( "/b/c/d", error.jsonPointer );
}

TEST(TestMaxDepth, ValuesThatTheSchemaDoesNotApplyToAreAccepted)
{
    Validator validator;
    EXPECT_TRUE( validate(validator, R"({"type": "array"})", nestedArrays(kVeryDeep)) );
}

TEST(TestMaxDepth, ValidatorCanBeReusedAfterLimitWasExceeded)
{
    const std::string schema = R"({"items": {"$ref": "#"}})";
    Validator validator;
    EXPECT_FALSE( validate(validator, schema, nestedArrays(Validator::kDefaultMaxDepth + 1)) );
    EXPECT_TRUE( validate(validator, schema, nestedArrays(Validator::kDefaultMaxDepth)) );
}

TEST(TestMaxDepth, DefaultLimitPreventsStackOverflow)
{
    Validator validator;
    ValidationResults results;

    const std::string arrays = nestedArrays(kVeryDeep);
    EXPECT_FALSE( validate(validator, R"({"items": {"$ref": "#"}})", arrays) );
    EXPECT_FALSE( validate(validator, R"({"items": {"$ref": "#"}})", arrays, &results) );
    EXPECT_FALSE( validate(validator, R"({"uniqueItems": true})", "[" + arrays + "," + arrays + "]") );
    EXPECT_FALSE( validate(validator, R"({"additionalProperties": {"$ref": "#"}})",
            nestedObjects(kVeryDeep)) );
}
