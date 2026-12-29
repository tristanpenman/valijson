#include <gtest/gtest.h>

#include <valijson/adapters/rapidjson_adapter.hpp>
#include <valijson/schema.hpp>
#include <valijson/schema_parser.hpp>
#include <valijson/validator.hpp>

#include <stdexcept>
#include <string>
#include <vector>

using valijson::Schema;
using valijson::SchemaParser;
using valijson::Validator;
using valijson::adapters::RapidJsonAdapter;

namespace {

// Nests a value in the given number of arrays or subschemas. Subschemas beyond
// 64 levels are not populated recursively.
std::string nest(const std::string &prefix, const std::string &json, const std::string &suffix,
        int depth)
{
    std::string result;
    for (int i = 0; i < depth; ++i) {
        result += prefix;
    }
    result += json;
    for (int i = 0; i < depth; ++i) {
        result += suffix;
    }

    return result;
}

bool validate(const Schema &schema, const std::string &json)
{
    rapidjson::Document document;
    document.Parse(json.c_str());
    EXPECT_FALSE(document.HasParseError());

    Validator validator;
    return validator.validate(schema, RapidJsonAdapter(document), nullptr);
}

} // namespace

TEST(TestSchemaParser, PopulatesRequiredPropertiesOfDeeplyNestedSchemas)
{
    // In Draft 3, 'required' is a constraint on the object with the property,
    // so it must also be found if the property is the first subschema that is
    // not populated recursively
    for (int depth = 60; depth < 70; ++depth) {
        rapidjson::Document document;
        document.Parse(nest(R"({"items": )",
                R"({"properties": {"name": {"type": "string", "required": true}}})", "}",
                depth).c_str());
        ASSERT_FALSE(document.HasParseError());

        Schema schema;
        SchemaParser parser(SchemaParser::kDraft3);
        parser.populateSchema(RapidJsonAdapter(document), schema);

        EXPECT_TRUE(validate(schema, nest("[", R"({"name": "a"})", "]", depth))) << depth;
        EXPECT_FALSE(validate(schema, nest("[", R"({"name": 1})", "]", depth))) << depth;
        EXPECT_FALSE(validate(schema, nest("[", "{}", "]", depth))) << depth;
    }
}

TEST(TestSchemaParser, DistinguishesPatternsWithSlashesFromNestedPatterns)
{
    rapidjson::Document document;
    document.Parse(R"({
        "patternProperties": {
            "^a/patternProperties/^b": {"type": "string"},
            "^a$": {"patternProperties": {"^b": {"type": "integer"}}},
            "^a": {"patternProperties": {"^b": {"type": "integer"}}}
        }
    })");
    ASSERT_FALSE(document.HasParseError());

    Schema schema;
    SchemaParser parser;
    parser.populateSchema(RapidJsonAdapter(document), schema);

    EXPECT_TRUE(validate(schema, R"({"a": {"b": 1}})"));
    EXPECT_FALSE(validate(schema, R"({"a": {"b": "c"}})"));
}

#if VALIJSON_USE_EXCEPTIONS
namespace {

// RapidJSON is used as it can parse documents of any depth without recursion,
// while other parsers limit the depth or overflow the stack
void parseNestedSchema(const std::string &prefix, const std::string &suffix, int depth)
{
    std::string json;
    for (int i = 0; i < depth; ++i) {
        json += prefix;
    }
    json += "{}";
    for (int i = 0; i < depth; ++i) {
        json += suffix;
    }

    rapidjson::Document document;
    document.Parse<rapidjson::kParseIterativeFlag>(json.c_str());
    ASSERT_FALSE(document.HasParseError());

    Schema schema;
    SchemaParser parser;
    parser.populateSchema(RapidJsonAdapter(document), schema);
}

} // namespace

TEST(TestSchemaParser, LimitsNestingOfSchemas)
{
    // Each level adds one reference token to the path of the subschema
    EXPECT_NO_THROW(parseNestedSchema(R"({"not": )", "}", 1024));
    EXPECT_THROW(parseNestedSchema(R"({"not": )", "}", 1025), std::runtime_error);
    EXPECT_THROW(parseNestedSchema(R"({"items": )", "}", 100000), std::runtime_error);

    // Each level adds two reference tokens
    EXPECT_NO_THROW(parseNestedSchema(R"({"allOf": [)", "]}", 512));
    EXPECT_THROW(parseNestedSchema(R"({"allOf": [)", "]}", 513), std::runtime_error);
    EXPECT_THROW(parseNestedSchema(R"({"properties": {"a": )", "}}", 100000), std::runtime_error);

    // Slashes in property names are not levels
    const std::string slashes(2000, '/');
    EXPECT_NO_THROW(parseNestedSchema("{\"properties\": {\"" + slashes + "\": ", "}}", 1));
}

TEST(TestSchemaParser, RegistersIdentifiersOfFetchedDocumentsBeforeLaterReferences)
{
    rapidjson::Document document;
    document.Parse(R"({
        "allOf": [
            {"$ref": "http://example.com/a.json"},
            {"$ref": "http://example.com/canonical"}
        ]
    })");
    ASSERT_FALSE(document.HasParseError());

    std::vector<std::string> fetched;
    const auto fetchDoc = [&fetched](const std::string &uri) {
        fetched.push_back(uri);
        auto *fetchedDocument = new rapidjson::Document();
        fetchedDocument->Parse(R"({"$id": "http://example.com/canonical", "type": "object"})");
        return fetchedDocument;
    };
    const auto freeDoc = [](const rapidjson::Document *fetchedDocument) {
        delete fetchedDocument;
    };

    Schema schema;
    SchemaParser parser;
    parser.populateSchema(RapidJsonAdapter(document), schema, fetchDoc, freeDoc);
    EXPECT_EQ(std::vector<std::string>{"http://example.com/a.json"}, fetched);
}

TEST(TestSchemaParser, DoesNotChangeOrderForSchemasWithManySubschemas)
{
    // Subschemas that are not nested do not add to the depth of recursion
    std::string json = R"({"allOf": [)";
    for (int i = 0; i < 100; ++i) {
        json += "{}, ";
    }
    json += R"(
        {"$ref": "http://example.com/a.json"},
        {"$ref": "http://example.com/canonical"}
    ]})";
    rapidjson::Document document;
    document.Parse(json.c_str());
    ASSERT_FALSE(document.HasParseError());

    std::vector<std::string> fetched;
    const auto fetchDoc = [&fetched](const std::string &uri) {
        fetched.push_back(uri);
        auto *fetchedDocument = new rapidjson::Document();
        fetchedDocument->Parse(R"({"$id": "http://example.com/canonical", "type": "object"})");
        return fetchedDocument;
    };
    const auto freeDoc = [](const rapidjson::Document *fetchedDocument) {
        delete fetchedDocument;
    };

    Schema schema;
    SchemaParser parser;
    parser.populateSchema(RapidJsonAdapter(document), schema, fetchDoc, freeDoc);
    EXPECT_EQ(std::vector<std::string>{"http://example.com/a.json"}, fetched);
}

TEST(TestSchemaParser, ResolvesRelativeReferencesInDeeplyNestedSchemas)
{
    // The reference is relative to the $id of the root
    rapidjson::Document document;
    document.Parse((R"({"$id": "http://example.com/schemas/root.json", "items": )" +
            nest(R"({"items": )", R"({"$ref": "name.json"})", "}", 99) + "}").c_str());
    ASSERT_FALSE(document.HasParseError());

    std::vector<std::string> fetched;
    const auto fetchDoc = [&fetched](const std::string &uri) {
        fetched.push_back(uri);
        auto *fetchedDocument = new rapidjson::Document();
        // The nested schema is populated after the document has been fetched
        fetchedDocument->Parse(nest(R"({"items": )", R"({"type": "string"})", "}", 100).c_str());
        return fetchedDocument;
    };
    const auto freeDoc = [](const rapidjson::Document *fetchedDocument) {
        delete fetchedDocument;
    };

    Schema schema;
    SchemaParser parser;
    parser.populateSchema(RapidJsonAdapter(document), schema, fetchDoc, freeDoc);
    EXPECT_EQ(std::vector<std::string>{"http://example.com/schemas/name.json"}, fetched);
    EXPECT_TRUE(validate(schema, nest("[", R"("a")", "]", 200)));
    EXPECT_FALSE(validate(schema, nest("[", "1", "]", 200)));
}
#endif
