#include <gtest/gtest.h>

#include <cstdint>
#include <iterator>
#include <limits>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

#include <valijson/adapters/simdjson_adapter.hpp>
#include <valijson/schema.hpp>
#include <valijson/schema_parser.hpp>
#include <valijson/utils/simdjson_utils.hpp>
#include <valijson/validator.hpp>

#define TEST_DATA_DIR "../tests/data/documents/"

using valijson::adapters::SimdJsonAdapter;
using valijson::adapters::SimdJsonDocument;

class TestSimdJsonAdapter : public testing::Test
{

};

namespace {

::testing::AssertionResult parse(SimdJsonDocument &document,
                                 const std::string &json)
{
    const auto error = document.parse(json);
    if (error != simdjson::SUCCESS) {
        return ::testing::AssertionFailure()
               << "Failed to parse '" << json
               << "': " << simdjson::error_message(error);
    }
    return ::testing::AssertionSuccess();
}

bool validate(const SimdJsonDocument &schemaDocument,
              const SimdJsonDocument &targetDocument)
{
    valijson::Schema schema;
    valijson::SchemaParser().populateSchema(SimdJsonAdapter(schemaDocument),
                                            schema);
    return valijson::Validator().validate(schema,
                                          SimdJsonAdapter(targetDocument),
                                          nullptr);
}

/// Container whose size() reports simdjson's saturated maximum.
struct SaturatedContainer
{
    static size_t size()
    {
        return 0xFFFFFF;
    }
    std::vector<int>::const_iterator begin() const
    {
        return values.begin();
    }
    std::vector<int>::const_iterator end() const
    {
        return values.end();
    }

    std::vector<int> values;
};

const SimdJsonDocument *fetchRemoteDocument(const std::string &uri)
{
    EXPECT_EQ("urn:example:remote", uri);
    auto document = std::make_unique<SimdJsonDocument>();
    if (document->parse(std::string(
            R"({"properties":{"test":{"type":"string"}}})")) !=
        simdjson::SUCCESS) {
        return nullptr;
    }
    return document.release();
}

void freeRemoteDocument(const SimdJsonDocument *document)
{
    delete document;
}

} // namespace

TEST_F(TestSimdJsonAdapter, BasicArrayIteration)
{
    simdjson::dom::parser parser;
    simdjson::dom::element document;
    ASSERT_EQ(simdjson::SUCCESS, parser.parse(std::string("[0.0,1.0,2.0]")).get(document));
    SimdJsonAdapter adapter(document);
#if VALIJSON_USE_EXCEPTIONS
    ASSERT_NO_THROW( adapter.getArray() );
    ASSERT_ANY_THROW( adapter.getBool() );
    ASSERT_ANY_THROW( adapter.getDouble() );
    ASSERT_ANY_THROW( adapter.getObject() );
    ASSERT_ANY_THROW( adapter.getString() );
#endif

    EXPECT_EQ(3u, adapter.getArray().size());
    EXPECT_EQ(3u, adapter.getArraySize());
    unsigned int expectedValue = 0;
    for (const SimdJsonAdapter value : adapter.getArray()) {
        ASSERT_TRUE(value.isNumber());
        EXPECT_EQ(double(expectedValue), value.getDouble());
        expectedValue++;
    }
    EXPECT_EQ(3u, expectedValue);
}

TEST_F(TestSimdJsonAdapter, BasicObjectIteration)
{
    simdjson::dom::parser parser;
    simdjson::dom::element document;
    ASSERT_EQ(simdjson::SUCCESS, parser.parse(std::string(R"({"0":0.0,"1":1.0,"2":2.0})")).get(document));
    SimdJsonAdapter adapter(document);
#if VALIJSON_USE_EXCEPTIONS
    ASSERT_NO_THROW( adapter.getObject() );
    ASSERT_ANY_THROW( adapter.getArray() );
    ASSERT_ANY_THROW( adapter.getBool() );
    ASSERT_ANY_THROW( adapter.getDouble() );
    ASSERT_ANY_THROW( adapter.getString() );
#endif

    EXPECT_EQ(3u, adapter.getObject().size());
    EXPECT_EQ(3u, adapter.getObjectSize());
    unsigned int expectedValue = 0;
    for (const SimdJsonAdapter::ObjectMember member : adapter.getObject()) {
        ASSERT_TRUE(member.second.isNumber());
        EXPECT_EQ(std::to_string(expectedValue), member.first);
        EXPECT_EQ(double(expectedValue), member.second.getDouble());
        expectedValue++;
    }
    EXPECT_EQ(3u, expectedValue);
}

TEST_F(TestSimdJsonAdapter, EmptyContainers)
{
    SimdJsonDocument document;
    ASSERT_TRUE(parse(document, R"({"array":[],"object":{}})"));
    const SimdJsonAdapter adapter(document);
    const auto object = adapter.getObject();

    const auto array = object.find("array")->second;
    EXPECT_TRUE(array.isArray());
    EXPECT_EQ(0u, array.getArraySize());
    EXPECT_TRUE(array.getArray().begin() == array.getArray().end());
    EXPECT_TRUE(array.maybeObject());

    const auto member = object.find("object")->second;
    EXPECT_TRUE(member.isObject());
    EXPECT_EQ(0u, member.getObjectSize());
    EXPECT_TRUE(member.getObject().begin() == member.getObject().end());
    EXPECT_TRUE(member.maybeArray());
}

TEST_F(TestSimdJsonAdapter, DefaultAdapterIsEmptyObject)
{
    const SimdJsonAdapter adapter;
    EXPECT_TRUE(adapter.isObject());
    EXPECT_FALSE(adapter.isArray());
    EXPECT_FALSE(adapter.isBool());
    EXPECT_FALSE(adapter.isNull());
    EXPECT_FALSE(adapter.isNumber());
    EXPECT_FALSE(adapter.isString());
    EXPECT_EQ(0u, adapter.getObjectSize());
    const auto object = adapter.getObject();
    EXPECT_TRUE(object.begin() == object.end());
    EXPECT_TRUE(object.find("missing") == object.end());

    SimdJsonDocument emptyObject;
    ASSERT_TRUE(parse(emptyObject, "{}"));
    EXPECT_TRUE(adapter.equalTo(SimdJsonAdapter(emptyObject), true));

    std::unique_ptr<valijson::adapters::FrozenValue> frozen(adapter.freeze());
    EXPECT_TRUE(frozen->equalTo(SimdJsonAdapter(emptyObject), true));
}

TEST_F(TestSimdJsonAdapter, ScalarTypes)
{
    SimdJsonDocument document;
    ASSERT_TRUE(parse(document, R"([true,false,null,"text",42,-7,1.5,1.0])"));
    const auto array = SimdJsonAdapter(document).getArray();
    ASSERT_EQ(8u, array.size());
    auto it = array.begin();

    const SimdJsonAdapter trueValue = *it++;
    EXPECT_TRUE(trueValue.isBool());
    EXPECT_TRUE(trueValue.getBool());
    EXPECT_FALSE(trueValue.isNumber());
    EXPECT_TRUE(trueValue.maybeString());
    EXPECT_EQ("true", trueValue.asString());

    const SimdJsonAdapter falseValue = *it++;
    EXPECT_TRUE(falseValue.isBool());
    EXPECT_FALSE(falseValue.getBool());

    const SimdJsonAdapter nullValue = *it++;
    EXPECT_TRUE(nullValue.isNull());
    EXPECT_FALSE(nullValue.isObject());
    EXPECT_FALSE(nullValue.isBool());

    const SimdJsonAdapter stringValue = *it++;
    EXPECT_TRUE(stringValue.isString());
    EXPECT_EQ("text", stringValue.getString());
    EXPECT_FALSE(stringValue.isNumber());

    const SimdJsonAdapter integerValue = *it++;
    EXPECT_TRUE(integerValue.isInteger());
    EXPECT_FALSE(integerValue.isDouble());
    EXPECT_TRUE(integerValue.isNumber());
    EXPECT_EQ(42, integerValue.getInteger());
    EXPECT_EQ(42.0, integerValue.getNumber());
    EXPECT_EQ("42", integerValue.asString());

    const SimdJsonAdapter negativeValue = *it++;
    EXPECT_TRUE(negativeValue.isInteger());
    EXPECT_EQ(-7, negativeValue.getInteger());

    const SimdJsonAdapter doubleValue = *it++;
    EXPECT_TRUE(doubleValue.isDouble());
    EXPECT_FALSE(doubleValue.isInteger());
    EXPECT_TRUE(doubleValue.isNumber());
    EXPECT_EQ(1.5, doubleValue.getDouble());
    EXPECT_FALSE(doubleValue.maybeInteger());

    const SimdJsonAdapter integralDouble = *it++;
    EXPECT_TRUE(integralDouble.isDouble());
    EXPECT_FALSE(integralDouble.isInteger());
    EXPECT_TRUE(integralDouble.maybeInteger());
    EXPECT_EQ(1, integralDouble.asInteger());

    EXPECT_TRUE(it == array.end());
}

TEST_F(TestSimdJsonAdapter, IntegerRange)
{
    SimdJsonDocument document;
    ASSERT_TRUE(parse(document,
        "[9223372036854775807,-9223372036854775808,"
        "9223372036854775808,18446744073709551615]"));
    const auto array = SimdJsonAdapter(document).getArray();
    auto it = array.begin();

    const SimdJsonAdapter maxValue = *it++;
    EXPECT_TRUE(maxValue.isInteger());
    EXPECT_FALSE(maxValue.isDouble());
    EXPECT_EQ(std::numeric_limits<int64_t>::max(), maxValue.getInteger());

    const SimdJsonAdapter minValue = *it++;
    EXPECT_TRUE(minValue.isInteger());
    EXPECT_EQ(std::numeric_limits<int64_t>::min(), minValue.getInteger());

    // Values above INT64_MAX are exposed as doubles
    const SimdJsonAdapter aboveMax = *it++;
    EXPECT_FALSE(aboveMax.isInteger());
    EXPECT_TRUE(aboveMax.isDouble());
    EXPECT_TRUE(aboveMax.isNumber());
    EXPECT_EQ(9223372036854775808.0, aboveMax.getDouble());
    int64_t integer = 0;
    EXPECT_FALSE(aboveMax.getInteger(integer));

    const SimdJsonAdapter uint64Max = *it++;
    EXPECT_TRUE(uint64Max.isDouble());
    EXPECT_EQ(18446744073709551615.0, uint64Max.getDouble());

    // Integers outside the 64-bit range are rejected by simdjson
    SimdJsonDocument bignum;
    EXPECT_NE(simdjson::SUCCESS, bignum.parse("18446744073709551616"));
    EXPECT_FALSE(bignum.valid());
}

TEST_F(TestSimdJsonAdapter, ObjectFind)
{
    SimdJsonDocument document;
    ASSERT_TRUE(parse(document, R"({"":0,"a":1,"ab":2,"b":3})"));
    const auto object = SimdJsonAdapter(document).getObject();

    const auto empty = object.find("");
    ASSERT_NE(object.end(), empty);
    EXPECT_EQ("", empty->first);
    EXPECT_EQ(0, empty->second.getInteger());

    const auto a = object.find("a");
    ASSERT_NE(object.end(), a);
    EXPECT_EQ(1, a->second.getInteger());

    const auto ab = object.find("ab");
    ASSERT_NE(object.end(), ab);
    EXPECT_EQ(2, ab->second.getInteger());

    const auto b = object.find("b");
    ASSERT_NE(object.end(), b);
    EXPECT_EQ(3, b->second.getInteger());

    EXPECT_EQ(object.end(), object.find("abc"));
    EXPECT_EQ(object.end(), object.find("A"));
}

TEST_F(TestSimdJsonAdapter, ObjectArrayAndEmbeddedNulls)
{
    simdjson::dom::parser parser;
    simdjson::dom::element root;
    ASSERT_EQ(simdjson::SUCCESS, parser.parse(std::string(R"({"a\u0000b":["x\u0000y",true,null,42]})")).get(root));
    SimdJsonAdapter adapter(root);
    const auto object = adapter.getObject();
    EXPECT_EQ(object.end(), object.find("a"));
    const auto member = object.find(std::string("a\0b", 3));
    ASSERT_NE(object.end(), member);
    EXPECT_EQ(std::string("a\0b", 3), member->first);
    const auto array = member->second.getArray();
    ASSERT_EQ(4u, array.size());
    auto it = array.begin();
    EXPECT_EQ(std::string("x\0y", 3), (*it).getString());
    EXPECT_TRUE((*(++it)).getBool());
    EXPECT_TRUE((*(++it)).isNull());
    EXPECT_EQ(42, (*(++it)).getInteger());
}

TEST_F(TestSimdJsonAdapter, ArrayIteratorMovement)
{
    SimdJsonDocument document;
    ASSERT_TRUE(parse(document, "[10,20,30,40]"));
    const auto array = SimdJsonAdapter(document).getArray();

    auto it = array.end();
    --it;
    EXPECT_EQ(40, it->getInteger());
    --it;
    EXPECT_EQ(30, it->getInteger());

    const auto old = it++;
    EXPECT_EQ(30, old->getInteger());
    EXPECT_EQ(40, it->getInteger());

    it = array.begin();
    it.advance(3);
    EXPECT_EQ(40, it->getInteger());
    it.advance(-2);
    EXPECT_EQ(20, it->getInteger());
    it.advance(0);
    EXPECT_EQ(20, it->getInteger());
    --it;
    EXPECT_TRUE(it == array.begin());
    EXPECT_EQ(4, std::distance(array.begin(), array.end()));
}

TEST_F(TestSimdJsonAdapter, ObjectIteratorMovement)
{
    SimdJsonDocument document;
    ASSERT_TRUE(parse(document, R"({"a":1,"b":2,"c":3})"));
    const auto object = SimdJsonAdapter(document).getObject();

    auto it = object.end();
    --it;
    EXPECT_EQ("c", it->first);
    --it;
    EXPECT_EQ("b", it->first);
    EXPECT_EQ(2, it->second.getInteger());

    const auto old = it++;
    EXPECT_EQ("b", old->first);
    EXPECT_EQ("c", it->first);

    --it;
    --it;
    EXPECT_TRUE(it == object.begin());
    EXPECT_TRUE(it != object.end());
    EXPECT_EQ(3, std::distance(object.begin(), object.end()));
}

TEST_F(TestSimdJsonAdapter, SaturatedContainerSize)
{
    // A saturated size() must fall back to counting the elements
    SaturatedContainer container;
    container.values = {1, 2, 3};
    EXPECT_EQ(3u,
              valijson::internal::simdjsonContainerSize(container));
}

TEST_F(TestSimdJsonAdapter, ApplyCallbacks)
{
    SimdJsonDocument document;
    ASSERT_TRUE(parse(document, R"({"array":[1,2,3],"object":{"x":1,"y":2}})"));
    const SimdJsonAdapter adapter(document);
    const auto object = adapter.getObject();

    int64_t sum = 0;
    EXPECT_TRUE(object.find("array")->second.applyToArray(
        [&sum](const valijson::adapters::Adapter &value) {
            sum += value.getInteger();
            return true;
        }));
    EXPECT_EQ(6, sum);

    std::string keys;
    EXPECT_TRUE(object.find("object")->second.applyToObject(
        [&keys](const std::string &key, const valijson::adapters::Adapter &) {
            keys += key;
            return true;
        }));
    EXPECT_EQ("xy", keys);

    EXPECT_FALSE(adapter.applyToArray(
        [](const valijson::adapters::Adapter &) { return true; }));
}

TEST_F(TestSimdJsonAdapter, EqualTo)
{
    SimdJsonDocument first;
    SimdJsonDocument second;
    SimdJsonDocument reordered;
    SimdJsonDocument different;
    SimdJsonDocument strings;
    ASSERT_TRUE(parse(first, R"({"a":[1,2,{"b":null}],"c":true})"));
    ASSERT_TRUE(parse(second, R"({"a":[1,2,{"b":null}],"c":true})"));
    ASSERT_TRUE(parse(reordered, R"({"c":true,"a":[1,2,{"b":null}]})"));
    ASSERT_TRUE(parse(different, R"({"a":[1,2,{"b":0}],"c":true})"));
    ASSERT_TRUE(parse(strings, R"({"a":["1","2",{"b":null}],"c":"true"})"));

    const SimdJsonAdapter adapter(first);
    EXPECT_TRUE(adapter.equalTo(SimdJsonAdapter(second), true));
    EXPECT_TRUE(adapter.equalTo(SimdJsonAdapter(reordered), true));
    EXPECT_FALSE(adapter.equalTo(SimdJsonAdapter(different), true));
    EXPECT_FALSE(adapter.equalTo(SimdJsonAdapter(strings), true));
    EXPECT_TRUE(adapter.equalTo(SimdJsonAdapter(strings), false));
}

TEST_F(TestSimdJsonAdapter, FrozenValues)
{
    SimdJsonDocument document;
    ASSERT_TRUE(parse(document, R"({"a":[1,"x\u0000y",18446744073709551615]})"));
    std::unique_ptr<valijson::adapters::FrozenValue> frozen(
        SimdJsonAdapter(document).freeze());
    std::unique_ptr<valijson::adapters::FrozenValue> clone(frozen->clone());

    // Parsing another document must not affect frozen values
    ASSERT_TRUE(parse(document, R"({"a":[1,"x\u0000y",18446744073709551615]})"));
    EXPECT_TRUE(frozen->equalTo(SimdJsonAdapter(document), true));
    EXPECT_TRUE(clone->equalTo(SimdJsonAdapter(document), true));

    frozen.reset();
    EXPECT_TRUE(clone->equalTo(SimdJsonAdapter(document), true));

    ASSERT_TRUE(parse(document, R"({"a":[1,"x",18446744073709551615]})"));
    EXPECT_FALSE(clone->equalTo(SimdJsonAdapter(document), true));
}

TEST_F(TestSimdJsonAdapter, FrozenValuesOutliveSchemaDocument)
{
    valijson::Schema schema;
    {
        simdjson::dom::parser parser;
        simdjson::dom::element root;
        ASSERT_EQ(simdjson::SUCCESS, parser.parse(std::string(R"({"enum":[{"x":[1,"a\u0000b"]}]})")).get(root));
        valijson::SchemaParser().populateSchema(SimdJsonAdapter(root), schema);
    }

    simdjson::dom::parser parser;
    simdjson::dom::element target;
    ASSERT_EQ(simdjson::SUCCESS, parser.parse(std::string(R"({"x":[1,"a\u0000b"]})")).get(target));
    EXPECT_TRUE(valijson::Validator().validate(schema, SimdJsonAdapter(target), nullptr));
    ASSERT_EQ(simdjson::SUCCESS, parser.parse(std::string(R"({"x":[1,"a"]})")).get(target));
    EXPECT_FALSE(valijson::Validator().validate(schema, SimdJsonAdapter(target), nullptr));
}

TEST_F(TestSimdJsonAdapter, RejectsTemporaryDocuments)
{
    static_assert(std::is_constructible_v<SimdJsonAdapter,
                                          const SimdJsonDocument &>);
    static_assert(!std::is_constructible_v<SimdJsonAdapter, SimdJsonDocument>);
    static_assert(!std::is_constructible_v<SimdJsonAdapter,
                                           SimdJsonDocument &&>);
}

TEST_F(TestSimdJsonAdapter, DocumentState)
{
    SimdJsonDocument document;
    EXPECT_FALSE(document.valid());
#if VALIJSON_USE_EXCEPTIONS
    EXPECT_THROW(document.root(), std::runtime_error);
    EXPECT_THROW(SimdJsonAdapter{document}, std::runtime_error);
#endif

    ASSERT_TRUE(parse(document, R"({"value":1})"));
    EXPECT_TRUE(document.valid());
    EXPECT_TRUE(document.root().is_object());

    EXPECT_NE(simdjson::SUCCESS, document.parse("{"));
    EXPECT_FALSE(document.valid());
#if VALIJSON_USE_EXCEPTIONS
    EXPECT_THROW(document.root(), std::runtime_error);
#endif

    ASSERT_TRUE(parse(document, "[1]"));
    EXPECT_TRUE(document.valid());
    EXPECT_TRUE(SimdJsonAdapter(document).isArray());
}

TEST_F(TestSimdJsonAdapter, MovedDocuments)
{
    std::vector<SimdJsonDocument> documents;
    for (int i = 0; i < 16; ++i) {
        SimdJsonDocument document;
        ASSERT_TRUE(parse(document, "[" + std::to_string(i) + "]"));
        documents.push_back(std::move(document));
        // A moved-from document must not expose the moved parser's root
        EXPECT_FALSE(document.valid()); // NOLINT(bugprone-use-after-move)
    }
    for (int i = 0; i < 16; ++i) {
        const auto array = SimdJsonAdapter(documents[i]).getArray();
        EXPECT_EQ(i, array.begin()->getInteger());
    }

    SimdJsonDocument assigned;
    assigned = std::move(documents.front());
    EXPECT_TRUE(assigned.valid());
    EXPECT_FALSE(documents.front().valid());
    EXPECT_EQ(0, SimdJsonAdapter(assigned).getArray().begin()->getInteger());
}

TEST_F(TestSimdJsonAdapter, DocumentsKeepIndependentParsers)
{
    SimdJsonDocument first;
    SimdJsonDocument second;
    ASSERT_TRUE(parse(first, R"({"value":1})"));
    ASSERT_TRUE(parse(second, R"({"value":2})"));
    const SimdJsonAdapter firstAdapter(first);
    const SimdJsonAdapter secondAdapter(second);
    const auto firstObject = firstAdapter.getObject();
    const auto secondObject = secondAdapter.getObject();
    const auto firstValue = firstObject.find("value");
    const auto secondValue = secondObject.find("value");
    ASSERT_NE(firstObject.end(), firstValue);
    ASSERT_NE(secondObject.end(), secondValue);
    EXPECT_EQ(1, firstValue->second.getInteger());
    EXPECT_EQ(2, secondValue->second.getInteger());
}

TEST_F(TestSimdJsonAdapter, LoadDocument)
{
    SimdJsonDocument document;
    EXPECT_TRUE(valijson::utils::loadDocument(
        TEST_DATA_DIR "array_integers_1_2_3.json", document));
    EXPECT_TRUE(document.valid());
    EXPECT_EQ(3u, SimdJsonAdapter(document).getArraySize());

    EXPECT_FALSE(valijson::utils::loadDocument(
        TEST_DATA_DIR "nonexistent-simdjson-test-file.json", document));
}

TEST_F(TestSimdJsonAdapter, ParseAndLoadOverloads)
{
    SimdJsonDocument document;
    const simdjson::padded_string padded(std::string(R"({"value":[1,2]})"));
    EXPECT_EQ(simdjson::SUCCESS, document.parse(padded));
    EXPECT_TRUE(document.valid());
    EXPECT_EQ(2u, SimdJsonAdapter(document).getObject().find("value")
                      ->second.getArraySize());

    EXPECT_NE(simdjson::SUCCESS,
              document.parse(simdjson::padded_string(std::string("[1,"))));
    EXPECT_FALSE(document.valid());

    EXPECT_EQ(simdjson::SUCCESS,
              document.load(TEST_DATA_DIR "array_strings_1_2_3.json"));
    EXPECT_TRUE(document.valid());
    EXPECT_EQ("1", SimdJsonAdapter(document).getArray().begin()->getString());

    EXPECT_EQ(simdjson::IO_ERROR,
              document.load(TEST_DATA_DIR "nonexistent-simdjson-test-file.json"));
    EXPECT_FALSE(document.valid());
}

TEST_F(TestSimdJsonAdapter, Validation)
{
    SimdJsonDocument schema;
    ASSERT_TRUE(parse(schema, R"({
        "type": "object",
        "required": ["id", "tags"],
        "properties": {
            "id": {"type": "integer", "minimum": 1},
            "tags": {
                "type": "array",
                "items": {"type": "string"},
                "minItems": 1,
                "uniqueItems": true
            },
            "ratio": {"type": "number", "maximum": 1.5}
        },
        "additionalProperties": false
    })"));

    SimdJsonDocument target;
    ASSERT_TRUE(parse(target, R"({"id":1,"tags":["a","b"],"ratio":1.5})"));
    EXPECT_TRUE(validate(schema, target));

    ASSERT_TRUE(parse(target, R"({"id":0,"tags":["a"]})"));
    EXPECT_FALSE(validate(schema, target));
    ASSERT_TRUE(parse(target, R"({"id":1.5,"tags":["a"]})"));
    EXPECT_FALSE(validate(schema, target));
    ASSERT_TRUE(parse(target, R"({"id":1,"tags":[]})"));
    EXPECT_FALSE(validate(schema, target));
    ASSERT_TRUE(parse(target, R"({"id":1,"tags":["a","a"]})"));
    EXPECT_FALSE(validate(schema, target));
    ASSERT_TRUE(parse(target, R"({"id":1,"tags":[1]})"));
    EXPECT_FALSE(validate(schema, target));
    ASSERT_TRUE(parse(target, R"({"id":1,"tags":["a"],"ratio":2})"));
    EXPECT_FALSE(validate(schema, target));
    ASSERT_TRUE(parse(target, R"({"id":1,"tags":["a"],"extra":null})"));
    EXPECT_FALSE(validate(schema, target));
    ASSERT_TRUE(parse(target, R"({"id":1})"));
    EXPECT_FALSE(validate(schema, target));
    ASSERT_TRUE(parse(target, "[]"));
    EXPECT_FALSE(validate(schema, target));
}

TEST_F(TestSimdJsonAdapter, RemoteReferences)
{
    SimdJsonDocument schemaDocument;
    ASSERT_TRUE(parse(schemaDocument, R"({"$ref":"urn:example:remote"})"));

    valijson::Schema schema;
    valijson::SchemaParser().populateSchema(SimdJsonAdapter(schemaDocument),
                                            schema, fetchRemoteDocument,
                                            freeRemoteDocument);

    SimdJsonDocument target;
    ASSERT_TRUE(parse(target, R"({"test":"valid"})"));
    EXPECT_TRUE(valijson::Validator().validate(schema, SimdJsonAdapter(target),
                                               nullptr));
    ASSERT_TRUE(parse(target, R"({"test":123})"));
    EXPECT_FALSE(valijson::Validator().validate(schema, SimdJsonAdapter(target),
                                                nullptr));
}
