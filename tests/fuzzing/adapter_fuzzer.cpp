#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include <json/json.h>
#include <nlohmann/json.hpp>
#include <picojson.h>

#include <valijson/adapters/jsoncpp_adapter.hpp>
#include <valijson/adapters/nlohmann_json_adapter.hpp>
#include <valijson/adapters/picojson_adapter.hpp>
#include <valijson/adapters/rapidjson_adapter.hpp>
#include <valijson/schema_parser.hpp>
#include <valijson/validator.hpp>

using valijson::Schema;
using valijson::SchemaParser;
using valijson::Validator;
using valijson::adapters::Adapter;

/**
 * Checks that adapters for different JSON parsers produce the same results.
 *
 * The input is in the format of the JSON-Schema-Test-Suite: an array of test
 * cases, each with a schema and tests with data, optionally in the 'tests'
 * property of an object. It is parsed by each JSON parser, and if all of them
 * read the same document, every schema is parsed and every test is validated
 * with each adapter. The outcomes must be equal.
 *
 * json11 is left out, as it stores every number as a double and so cannot
 * tell 1.0 from 1.
 */

namespace {

/// Versions of JSON Schema that schemas are parsed with
constexpr SchemaParser::Version kVersions[] = {
    SchemaParser::kDraft3,
    SchemaParser::kDraft4,
    SchemaParser::kDraft6,
    SchemaParser::kDraft7,
};

/// Maximum nesting depth of the input, as some JSON parsers are recursive
constexpr size_t kMaxDepth = 64;

/// Outcomes of parsing schemas and validating data
enum Outcome : char
{
    kSchemaError = 'E',
    kValid = 'V',
    kInvalid = 'I',
    kValidationError = 'X',
};

bool exceedsMaxDepth(const std::string &json)
{
    size_t depth = 0;
    bool inString = false;
    for (size_t i = 0; i < json.size(); ++i) {
        const char c = json[i];
        if (inString) {
            if (c == '\\') {
                ++i;
            } else if (c == '"') {
                inString = false;
            }
        } else if (c == '"') {
            inString = true;
        } else if (c == '[' || c == '{') {
            if (++depth > kMaxDepth) {
                return true;
            }
        } else if ((c == ']' || c == '}') && depth > 0) {
            --depth;
        }
    }

    return false;
}

/// Parses a schema and validates the data of its tests with one adapter
template<typename AdapterType>
void runTestCase(const AdapterType &testCase, SchemaParser::Version version,
        std::string &outcomes)
{
    if (!testCase.isObject()) {
        return;
    }

    const typename AdapterType::Object object = testCase.getObject();
    const auto schemaItr = object.find("schema");
    const auto testsItr = object.find("tests");
    if (schemaItr == object.end() || testsItr == object.end() ||
            !testsItr->second.isArray()) {
        return;
    }

    Schema schema;
    SchemaParser parser(version);
    try {
        parser.populateSchema(schemaItr->second, schema);
    } catch (const std::exception &) {
        outcomes += kSchemaError;
        return;
    }

    for (const auto &test : testsItr->second.getArray()) {
        if (!test.isObject()) {
            continue;
        }

        const typename AdapterType::Object testObject = test.getObject();
        const auto dataItr = testObject.find("data");
        if (dataItr == testObject.end()) {
            continue;
        }

        for (const auto mode : {Validator::kStrongTypes, Validator::kWeakTypes}) {
            try {
                Validator validator(mode);
                outcomes += validator.validate(schema, dataItr->second, nullptr)
                        ? kValid : kInvalid;
            } catch (const std::exception &) {
                outcomes += kValidationError;
            }
        }
    }
}

template<typename AdapterType>
void runTestCases(const AdapterType &testCases, SchemaParser::Version version,
        std::string &outcomes)
{
    if (!testCases.isArray()) {
        return;
    }

    for (const auto &testCase : testCases.getArray()) {
        runTestCase(testCase, version, outcomes);
        outcomes += '|';
    }
}

template<typename AdapterType>
std::string run(const AdapterType &root, SchemaParser::Version version)
{
    std::string outcomes;
    if (root.isObject()) {
        const typename AdapterType::Object object = root.getObject();
        const auto testsItr = object.find("tests");
        if (testsItr != object.end()) {
            runTestCases(testsItr->second, version, outcomes);
        }
    } else {
        runTestCases(root, version, outcomes);
    }

    return outcomes;
}

struct Result
{
    const char *adapter;
    std::string outcomes;
};

void compare(const std::vector<Result> &results)
{
    for (const Result &result : results) {
        if (result.outcomes != results.front().outcomes) {
            std::fprintf(stderr, "%s: %s\n%s: %s\n", results.front().adapter,
                    results.front().outcomes.c_str(), result.adapter,
                    result.outcomes.c_str());
            std::abort();
        }
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    const std::string json(reinterpret_cast<const char *>(data), size);
    if (exceedsMaxDepth(json)) {
        return 0;
    }

    rapidjson::Document rapidJson;
    rapidJson.Parse<rapidjson::kParseIterativeFlag | rapidjson::kParseValidateEncodingFlag>(
            json.data(), json.size());
    if (rapidJson.HasParseError()) {
        return 0;
    }

    const nlohmann::json nlohmannJson = nlohmann::json::parse(json, nullptr, false);
    if (nlohmannJson.is_discarded()) {
        return 0;
    }

    picojson::value picoJson;
    if (!picojson::parse(picoJson, json).empty()) {
        return 0;
    }

    Json::Value jsonCpp;
    {
        Json::CharReaderBuilder builder;
        builder["rejectDupKeys"] = true;
        std::string errors;
        const std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
        if (!reader->parse(json.data(), json.data() + json.size(), &jsonCpp, &errors)) {
            return 0;
        }
    }

    const valijson::adapters::RapidJsonAdapter rapidJsonAdapter(rapidJson);
    const valijson::adapters::NlohmannJsonAdapter nlohmannJsonAdapter(nlohmannJson);
    const valijson::adapters::PicoJsonAdapter picoJsonAdapter(picoJson);
    const valijson::adapters::JsonCppAdapter jsonCppAdapter(jsonCpp);

    // The JSON parsers differ in how they read some documents, e.g. duplicate
    // object members or numbers that are out of range. Only documents that
    // all of them read the same way are compared.
    const Adapter *adapters[] = {&nlohmannJsonAdapter, &picoJsonAdapter, &jsonCppAdapter};
    for (const Adapter *adapter : adapters) {
        if (!rapidJsonAdapter.equalTo(*adapter, true) ||
                !adapter->equalTo(rapidJsonAdapter, true)) {
            return 0;
        }
    }

    const SchemaParser::Version version =
            kVersions[size % (sizeof(kVersions) / sizeof(kVersions[0]))];

    compare({
        {"rapidjson", run(rapidJsonAdapter, version)},
        {"nlohmann", run(nlohmannJsonAdapter, version)},
        {"picojson", run(picoJsonAdapter, version)},
        {"jsoncpp", run(jsonCppAdapter, version)},
    });

    return 0;
}
