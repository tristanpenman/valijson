#include <cstdlib>
#include <memory>
#include <string>

#include <gtest/gtest.h>

#include <valijson/internal/json_pointer.hpp>
#include <valijson/adapters/rapidjson_adapter.hpp>
#include <valijson/schema.hpp>
#include <valijson/schema_parser.hpp>
#include <valijson/utils/rapidjson_utils.hpp>

#define TEST_DATA_DIR "../tests/data"

using valijson::adapters::RapidJsonAdapter;
using valijson::internal::json_pointer::isJsonPointer;
using valijson::internal::json_pointer::isRelativeJsonPointer;
using valijson::internal::json_pointer::resolveJsonPointer;
using valijson::utils::loadDocument;
using valijson::Schema;
using valijson::SchemaParser;

typedef rapidjson::MemoryPoolAllocator<rapidjson::CrtAllocator> RapidJsonCrtAllocator;

class TestJsonPointer : public testing::Test
{

};

struct JsonPointerTestCase
{
    /// Description of test case
    std::string description;

    /// Document to traverse when resolving the JSON Pointer
    rapidjson::Value value;

    /// JSON Pointer that should guide traversal of the document
    std::string jsonPointer;

    /// Optional reference to the expected result from the original document
    rapidjson::Value *expectedValue;
};

std::vector<std::shared_ptr<JsonPointerTestCase> >
        testCasesForSingleLevelObjectPointers(
                RapidJsonCrtAllocator &allocator)
{
    typedef std::shared_ptr<JsonPointerTestCase> TestCase;

    std::vector<TestCase> testCases;

    TestCase testCase = std::make_shared<JsonPointerTestCase>();
    testCase->description = "Resolving '#' should cause an exception to be thrown";
    testCase->value.SetNull();
    testCase->jsonPointer = "#";
    testCase->expectedValue = nullptr;
    testCases.push_back(testCase);

    testCase = std::make_shared<JsonPointerTestCase>();
    testCase->description = "Resolving an empty string should return the root node";
    testCase->value.SetNull();
    testCase->jsonPointer = "";
    testCase->expectedValue = &testCase->value;
    testCases.push_back(testCase);

    testCase = std::make_shared<JsonPointerTestCase>();
    testCase->description = "Resolving '/' should return the root node";
    testCase->value.SetNull();
    testCase->jsonPointer = "/";
    testCase->expectedValue = &testCase->value;
    testCases.push_back(testCase);

    testCase = std::make_shared<JsonPointerTestCase>();
    testCase->description = "Resolving '//' should return the root node";
    testCase->value.SetNull();
    testCase->jsonPointer = "//";
    testCase->expectedValue = &testCase->value;
    testCases.push_back(testCase);

    testCase = std::make_shared<JsonPointerTestCase>();
    testCase->description = "Resolve '/test' in object containing one member named 'test'";
    testCase->value.SetObject();
    testCase->value.AddMember("test", "test", allocator);
    testCase->jsonPointer = "/test";
    testCase->expectedValue = &testCase->value.FindMember("test")->value;
    testCases.push_back(testCase);

    testCase = std::make_shared<JsonPointerTestCase>();
    testCase->description = "Resolve '/test/' in object containing one member named 'test'";
    testCase->value.SetObject();
    testCase->value.AddMember("test", "test", allocator);
    testCase->jsonPointer = "/test/";
    testCase->expectedValue = &testCase->value.FindMember("test")->value;
    testCases.push_back(testCase);

    testCase = std::make_shared<JsonPointerTestCase>();
    testCase->description = "Resolve '//test//' in object containing one member named 'test'";
    testCase->value.SetObject();
    testCase->value.AddMember("test", "test", allocator);
    testCase->jsonPointer = "//test//";
    testCase->expectedValue = &testCase->value.FindMember("test")->value;
    testCases.push_back(testCase);

    testCase = std::make_shared<JsonPointerTestCase>();
    testCase->description = "Resolve '/missing' in object containing one member name 'test'";
    testCase->value.SetObject();
    testCase->value.AddMember("test", "test", allocator);
    testCase->jsonPointer = "/missing";
    testCase->expectedValue = nullptr;
    testCases.push_back(testCase);

    {
        rapidjson::Value nonemptyString;
        nonemptyString.SetString("hello, world");

        testCase = std::make_shared<JsonPointerTestCase>();
        testCase->description = "Resolve '/value/foo' fails because 'value' is not an object (but a non empty string)";
        testCase->value.SetObject();
        testCase->value.AddMember("value", nonemptyString, allocator);
        testCase->jsonPointer = "/value/bar";
        testCase->expectedValue = &testCase->value;
        testCase->expectedValue = nullptr;
        testCases.push_back(testCase);
    }

    {
        rapidjson::Value emptyString;
        emptyString.SetString("");

        testCase = std::make_shared<JsonPointerTestCase>();
        testCase->description = "Resolve '/empty/after_empty' fails because 'empty' is an empty string";
        testCase->value.SetObject();
        testCase->value.AddMember("empty", emptyString, allocator);
        testCase->jsonPointer = "/empty/after_empty";
        testCase->expectedValue = nullptr;
        testCases.push_back(testCase);
    }

    {
        rapidjson::Value testArray;
        testArray.SetArray();
        testArray.PushBack("test0", allocator);
        testArray.PushBack("test1", allocator);
        testArray.PushBack("test2", allocator);

        testCase = std::make_shared<JsonPointerTestCase>();
        testCase->description = "Resolve '/test/0' in object containing one member containing an array with 3 elements";
        testCase->value.SetObject();
        testCase->value.AddMember("test", testArray, allocator);
        testCase->jsonPointer = "/test/0";
        testCase->expectedValue = &testCase->value.FindMember("test")->value[rapidjson::SizeType(0)];
        testCases.push_back(testCase);
    }

    {
        rapidjson::Value testArray;
        testArray.SetArray();
        testArray.PushBack("test0", allocator);
        testArray.PushBack("test1", allocator);
        testArray.PushBack("test2", allocator);

        testCase = std::make_shared<JsonPointerTestCase>();
        testCase->description = "Resolve '/test/1' in object containing one member containing an array with 3 elements";
        testCase->value.SetObject();
        testCase->value.AddMember("test", testArray, allocator);
        testCase->jsonPointer = "/test/1";
        testCase->expectedValue = &testCase->value.FindMember("test")->value[rapidjson::SizeType(1)];
        testCases.push_back(testCase);
    }

    {
        rapidjson::Value testArray;
        testArray.SetArray();
        testArray.PushBack("test0", allocator);
        testArray.PushBack("test1", allocator);
        testArray.PushBack("test2", allocator);

        testCase = std::make_shared<JsonPointerTestCase>();
        testCase->description = "Resolve '/test/2' in object containing one member containing an array with 3 elements";
        testCase->value.SetObject();
        testCase->value.AddMember("test", testArray, allocator);
        testCase->jsonPointer = "/test/2";
        testCase->expectedValue = &testCase->value.FindMember("test")->value[rapidjson::SizeType(2)];
        testCases.push_back(testCase);
    }

    {
        rapidjson::Value testArray;
        testArray.SetArray();
        testArray.PushBack("test0", allocator);
        testArray.PushBack("test1", allocator);
        testArray.PushBack("test2", allocator);

        testCase = std::make_shared<JsonPointerTestCase>();
        testCase->description = "Resolving '/test/3' in object containing one member containing "
                "an array with 3 elements should throw an exception";
        testCase->value.SetObject();
        testCase->value.AddMember("test", testArray, allocator);
        testCase->jsonPointer = "/test/3";
        testCase->expectedValue = nullptr;
        testCases.push_back(testCase);
    }

    {
        rapidjson::Value testArray;
        testArray.SetArray();
        testArray.PushBack("test0", allocator);
        testArray.PushBack("test1", allocator);
        testArray.PushBack("test2", allocator);

        testCase = std::make_shared<JsonPointerTestCase>();
        testCase->description = "Resolving '/test/99999999999999999999999999999999' in object containing "
                "one member containing an array with 3 elements should throw an exception, since the "
                "reference token is a syntactically valid but out-of-range non-negative integer";
        testCase->value.SetObject();
        testCase->value.AddMember("test", testArray, allocator);
        testCase->jsonPointer = "/test/99999999999999999999999999999999";
        testCase->expectedValue = nullptr;
        testCases.push_back(testCase);
    }

    //
    // Allow the "-" character is not useful within the context of this library,
    // there is an explicit check for it, so that a custom error message can
    // be included in the exception that is thrown.
    //
    // From the JSON Pointer specification (RFC 6901, April 2013):
    //
    //    Note that the use of the "-" character to index an array will always
    //    result in such an error condition because by definition it refers to
    //    a nonexistent array element.  Thus, applications of JSON Pointer need
    //    to specify how that character is to be handled, if it is to be
    //    useful.
    //

    {
        rapidjson::Value testArray;
        testArray.SetArray();
        testArray.PushBack("test0", allocator);
        testArray.PushBack("test1", allocator);
        testArray.PushBack("test2", allocator);

        testCase = std::make_shared<JsonPointerTestCase>();
        testCase->description = "Resolving '/test/-' in object containing one member containing "
                "an array with 3 elements should throw an exception";
        testCase->value.SetNull();
        testCase->jsonPointer = "/test/-";
        testCase->expectedValue = nullptr;
        testCases.push_back(testCase);
    }

    //
    // The following tests ensure that escape sequences are handled correctly.
    //
    // From the JSON Pointer specification (RFC 6901, April 2013):
    //
    //    Evaluation of each reference token begins by decoding any escaped
    //    character sequence.  This is performed by first transforming any
    //    occurrence of the sequence '~1' to '/', and then transforming any
    //    occurrence of the sequence '~0' to '~'.  By performing the
    //    substitutions in this order, an implementation avoids the error of
    //    turning '~01' first into '~1' and then into '/', which would be
    //    incorrect (the string '~01' correctly becomes '~1' after
    //    transformation).
    //

    {
        rapidjson::Value value;
        value.SetDouble(10.);

        testCase = std::make_shared<JsonPointerTestCase>();
        testCase->description = "Resolving '/hello~1world' in object containing one member named "
                "'hello/world' should return the associated value";
        testCase->value.SetObject();
        testCase->value.AddMember("hello/world", value, allocator);
        testCase->jsonPointer = "/hello~1world";
        testCase->expectedValue = &testCase->value.FindMember("hello/world")->value;
        testCases.push_back(testCase);
    }

    {
        rapidjson::Value value;
        value.SetDouble(10.);

        testCase = std::make_shared<JsonPointerTestCase>();
        testCase->description = "Resolving '/hello~0world' in object containing one member named "
                "'hello~world' should return the associated value";
        testCase->value.SetObject();
        testCase->value.AddMember("hello~world", value, allocator);
        testCase->jsonPointer = "/hello~0world";
        testCase->expectedValue = &testCase->value.FindMember("hello~world")->value;
        testCases.push_back(testCase);
    }

    {
        rapidjson::Value value;
        value.SetDouble(10.);

        testCase = std::make_shared<JsonPointerTestCase>();
        testCase->description = "Resolving '/hello~01world' in object containing one member named "
                "'hello~1world' should return the associated value";
        testCase->value.SetObject();
        testCase->value.AddMember("hello~1world", value, allocator);
        testCase->jsonPointer = "/hello~01world";
        testCase->expectedValue = &testCase->value.FindMember("hello~1world")->value;
        testCases.push_back(testCase);
    }

    return testCases;
}

TEST_F(TestJsonPointer, JsonPointerTestCases)
{
    typedef std::vector<std::shared_ptr<JsonPointerTestCase> > TestCases;

    // Ensure memory used for test cases is freed when test function completes
    rapidjson::MemoryPoolAllocator<rapidjson::CrtAllocator> allocator;

    TestCases testCases = testCasesForSingleLevelObjectPointers(allocator);

    for (const auto & testCase : testCases) {
        const std::string &jsonPointer = testCase->jsonPointer;
        const RapidJsonAdapter valueAdapter(testCase->value);
        if (testCase->expectedValue) {
            const RapidJsonAdapter expectedAdapter(*(testCase->expectedValue));
            const RapidJsonAdapter actualAdapter = resolveJsonPointer(valueAdapter, jsonPointer);
            EXPECT_TRUE(actualAdapter.equalTo(expectedAdapter, true)) << testCase->description;
        } else {
            // Since the tests with throwing disabled will abort, we can't
            // do anything here.

#if VALIJSON_USE_EXCEPTIONS
            EXPECT_THROW(resolveJsonPointer(valueAdapter, jsonPointer), std::runtime_error) << testCase->description;
#endif
        }
    }
}

TEST_F(TestJsonPointer, CircularReferences)
{
    // Load schema document
    rapidjson::Document schemaDocument;
    ASSERT_TRUE( loadDocument(TEST_DATA_DIR "/schemas/circular_reference.schema.json", schemaDocument) );
    RapidJsonAdapter schemaAdapter(schemaDocument);

    // Attempt to parse schema
    Schema schema;
    SchemaParser parser;
    EXPECT_THROW(parser.populateSchema(schemaAdapter, schema), std::runtime_error);
}

TEST_F(TestJsonPointer, CircularReferencesThroughIdentifiers)
{
    // Load schema document
    rapidjson::Document schemaDocument;
    ASSERT_TRUE( loadDocument(TEST_DATA_DIR "/schemas/circular_reference_through_id.schema.json", schemaDocument) );
    RapidJsonAdapter schemaAdapter(schemaDocument);

    // Attempt to parse schema
    Schema schema;
    SchemaParser parser;
    EXPECT_THROW(parser.populateSchema(schemaAdapter, schema), std::runtime_error);
}

#if VALIJSON_USE_EXCEPTIONS
namespace {

const rapidjson::Document *
fetchCircularReferenceDocument(const std::string &uri)
{
    // Two remote documents that refer to each other
    const char *json = nullptr;
    if (uri == "http://a.example/a.json") {
        json = R"({"$ref": "http://b.example/b.json"})";
    } else if (uri == "http://b.example/b.json") {
        json = R"({"$ref": "http://a.example/a.json"})";
    } else {
        return nullptr;
    }

    auto *document = new rapidjson::Document();
    document->Parse(json);
    return document;
}

void freeCircularReferenceDocument(const rapidjson::Document *document)
{
    delete document;
}

} // namespace

TEST_F(TestJsonPointer, CircularReferencesFromRootReference)
{
    // Regression tests for issue #200: cycles of JSON References used to
    // cause unbounded recursion while parsing the schema
    const char *schemas[] = {
        // Comment 2887816751: cycle reached from a reference at the root
        R"({
            "$ref": "#/foo",
            "foo": {"$ref": "#/bar"},
            "bar": {"$ref": "#/foo"}
        })",
        // Root schema referring to itself through its $id
        R"({
            "$id": "http://example.com/root.json",
            "$ref": "http://example.com/root.json"
        })",
        // Cycle across remote documents, reached from the root
        R"({"$ref": "http://a.example/a.json"})",
        // Cycle across remote documents, reached from a subschema
        R"({"properties": {"foo": {"$ref": "http://a.example/a.json"}}})",
        // Cycle within a document with a relative $id that contains a directory,
        // reached from the root
        R"({
            "$id": "a/root.json",
            "$ref": "#/foo",
            "foo": {"$ref": "#/foo"}
        })",
        // The same cycle, reached from a subschema
        R"({
            "$id": "a/root.json",
            "allOf": [{"$ref": "#/foo"}],
            "foo": {"$ref": "#/foo"}
        })",
    };

    for (const char *json : schemas) {
        rapidjson::Document schemaDocument;
        schemaDocument.Parse(json);
        ASSERT_FALSE(schemaDocument.HasParseError()) << json;
        RapidJsonAdapter schemaAdapter(schemaDocument);

        Schema schema;
        SchemaParser parser(SchemaParser::kDraft7);
        EXPECT_THROW(parser.populateSchema(schemaAdapter, schema,
                                           fetchCircularReferenceDocument,
                                           freeCircularReferenceDocument),
                     std::runtime_error)
            << json;
    }
}

TEST_F(TestJsonPointer, PlainNameNotFoundInFetchedDocument)
{
    // The document can be fetched, but none of its schemas have that name
    rapidjson::Document schemaDocument;
    schemaDocument.Parse(R"({"properties": {"foo": {"$ref": "http://a.example/a.json#foo"}}})");
    ASSERT_FALSE(schemaDocument.HasParseError());
    RapidJsonAdapter schemaAdapter(schemaDocument);

    Schema schema;
    SchemaParser parser(SchemaParser::kDraft7);
    EXPECT_THROW(parser.populateSchema(schemaAdapter, schema,
                                       fetchCircularReferenceDocument,
                                       freeCircularReferenceDocument),
                 std::runtime_error);
}
#endif

TEST(TestJsonPointerSyntax, AcceptsJsonPointers)
{
    EXPECT_TRUE(isJsonPointer(""));
    EXPECT_TRUE(isJsonPointer("/"));
    EXPECT_TRUE(isJsonPointer("/foo/bar"));
    EXPECT_TRUE(isJsonPointer("/foo//bar"));
    EXPECT_TRUE(isJsonPointer("/foo/bar/"));
    EXPECT_TRUE(isJsonPointer("/a~1b/m~0n"));
    EXPECT_TRUE(isJsonPointer("/~1~0~0~1~1"));
    EXPECT_TRUE(isJsonPointer("/c%d/e^f/ "));
    EXPECT_TRUE(isJsonPointer(std::string("/foo\0bar", 8)));
}

TEST(TestJsonPointerSyntax, RejectsInvalidJsonPointers)
{
    EXPECT_FALSE(isJsonPointer("a"));
    EXPECT_FALSE(isJsonPointer("0"));
    EXPECT_FALSE(isJsonPointer("#"));
    EXPECT_FALSE(isJsonPointer("#/"));
    EXPECT_FALSE(isJsonPointer("/foo/bar~"));
    EXPECT_FALSE(isJsonPointer("/~2"));
    EXPECT_FALSE(isJsonPointer("/~-1"));
    EXPECT_FALSE(isJsonPointer("/~~"));
    EXPECT_FALSE(isJsonPointer(std::string("/~\0", 3)));
}

TEST(TestJsonPointerSyntax, AcceptsRelativeJsonPointers)
{
    EXPECT_TRUE(isRelativeJsonPointer("0"));
    EXPECT_TRUE(isRelativeJsonPointer("1"));
    EXPECT_TRUE(isRelativeJsonPointer("0#"));
    EXPECT_TRUE(isRelativeJsonPointer("0/foo/bar"));
    EXPECT_TRUE(isRelativeJsonPointer("120/foo/bar"));
    EXPECT_TRUE(isRelativeJsonPointer("2/0/baz/1/zip"));
}

TEST(TestJsonPointerSyntax, RejectsInvalidRelativeJsonPointers)
{
    EXPECT_FALSE(isRelativeJsonPointer(""));
    EXPECT_FALSE(isRelativeJsonPointer("#"));
    EXPECT_FALSE(isRelativeJsonPointer("/foo/bar"));
    EXPECT_FALSE(isRelativeJsonPointer("-1/foo/bar"));
    EXPECT_FALSE(isRelativeJsonPointer("+1/foo/bar"));
    EXPECT_FALSE(isRelativeJsonPointer("01/a"));
    EXPECT_FALSE(isRelativeJsonPointer("01#"));
    EXPECT_FALSE(isRelativeJsonPointer("0##"));
    EXPECT_FALSE(isRelativeJsonPointer("0/foo~"));
}

#if VALIJSON_USE_EXCEPTIONS
TEST_F(TestJsonPointer, RejectsMalformedArrayIndexTokens)
{
    rapidjson::Document document;
    document.Parse(R"(["test0", "test1", "test2"])");
    ASSERT_FALSE(document.HasParseError());
    const RapidJsonAdapter adapter(document);

    // std::stoul() would parse a numeric prefix of each of these tokens
    for (const char *pointer : {"/1abc", "/+1", "/ 1", "/1 ", "/-0", "/0x1"}) {
        EXPECT_THROW(resolveJsonPointer(adapter, pointer), std::runtime_error)
                << pointer;
    }

    rapidjson::Document expected;
    expected.Parse(R"("test1")");
    ASSERT_FALSE(expected.HasParseError());
    EXPECT_TRUE(resolveJsonPointer(adapter, "/1").equalTo(
            RapidJsonAdapter(expected), true));
}

TEST_F(TestJsonPointer, RejectsMalformedPercentEncodedTokens)
{
    rapidjson::Document document;
    document.Parse(R"({"A": 1})");
    ASSERT_FALSE(document.HasParseError());
    const RapidJsonAdapter adapter(document);

    // strtoul() would accept a sign or leading whitespace, and report no
    // conversion (decoding to a null byte) for "%zz"
    for (const char *pointer : {"/%-1", "/%+1", "/% 1", "/%zz", "/%4g"}) {
        EXPECT_THROW(resolveJsonPointer(adapter, pointer), std::runtime_error)
                << pointer;
    }

    rapidjson::Document expected;
    expected.Parse("1");
    ASSERT_FALSE(expected.HasParseError());
    EXPECT_TRUE(resolveJsonPointer(adapter, "/%41").equalTo(
            RapidJsonAdapter(expected), true));
}
#endif
