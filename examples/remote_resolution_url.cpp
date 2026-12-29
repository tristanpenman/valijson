/**
 * @file
 *
 * @brief Demonstrates resolution of remote JSON references using cURLpp
 *
 */

#include <fstream>
#include <iostream>
#include <stdexcept>

#include <curlpp/cURLpp.hpp>
#include <curlpp/Easy.hpp>
#include <curlpp/Option.hpp>
#include <curlpp/Types.hpp>

#include <valijson/adapters/rapidjson_adapter.hpp>
#include <valijson/utils/rapidjson_utils.hpp>
#include <valijson/schema.hpp>
#include <valijson/schema_parser.hpp>
#include <valijson/validation_results.hpp>
#include <valijson/validator.hpp>

using std::cerr;
using std::cout;
using std::endl;

using valijson::Schema;
using valijson::SchemaParser;
using valijson::Validator;
using valijson::ValidationResults;
using valijson::adapters::RapidJsonAdapter;

const rapidjson::Document * fetchDocument(const std::string &uri)
{
    cout << "Fetching " << uri << "..." << endl;
    curlpp::Cleanup myCleanup;
    std::ostringstream os;
    curlpp::Easy request;
    request.setOpt<curlpp::OptionTrait<std::string, CURLOPT_URL>>(uri);
    request.setOpt<curlpp::OptionTrait<curlpp::types::WriteFunctionFunctor,
        CURLOPT_WRITEFUNCTION>>(
            [&os](char *data, size_t size, size_t count) {
                const size_t bytes = size * count;
                os.write(data, static_cast<std::streamsize>(bytes));
                return bytes;
            });
    request.perform();
    rapidjson::Document *fetchedRoot = new rapidjson::Document();
    fetchedRoot->template Parse<0>(os.str().c_str());
    return fetchedRoot;
}

void freeDocument(const rapidjson::Document *adapter)
{
    delete adapter;
}

int main(int argc, char *argv[])
{
    if (argc != 3) {
        cerr << "Usage: " << argv[0] << " <schema document> <test/target document>" << endl;
        return 1;
    }

    // Load the document containing the schema
    rapidjson::Document schemaDocument;
    if (!valijson::utils::loadDocument(argv[1], schemaDocument)) {
        cerr << "Failed to load schema document." << endl;
        return 1;
    }

    // Load the document that is to be validated
    rapidjson::Document targetDocument;
    if (!valijson::utils::loadDocument(argv[2], targetDocument)) {
        cerr << "Failed to load target document." << endl;
        return 1;
    }

    // Parse the json schema into an internal schema format
    Schema schema;
    SchemaParser parser;
    RapidJsonAdapter schemaDocumentAdapter(schemaDocument);
    try {
        parser.populateSchema(schemaDocumentAdapter, schema, fetchDocument, freeDocument);
    } catch (std::exception &e) {
        cerr << "Failed to parse schema: " << e.what() << endl;
        return 1;
    }

    // Perform validation
    Validator validator(Validator::kWeakTypes);
    ValidationResults results;
    RapidJsonAdapter targetDocumentAdapter(targetDocument);
    if (validator.validate(schema, targetDocumentAdapter, &results)) {
        std::cerr << "Validation succeeded." << std::endl;
        return 0;
    }

    std::cerr << "Validation failed." << endl;
    ValidationResults::Error error;
    unsigned int errorNum = 1;
    while (results.popError(error)) {
        std::cerr << "Error #" << errorNum << std::endl;
        std::cerr << " @ " << error.jsonPointer << std::endl;
        std::cerr << " - " << error.description << std::endl;
        ++errorNum;
    }

    return 1;
}
