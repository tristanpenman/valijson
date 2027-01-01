#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <valijson/adapters/rapidjson_adapter.hpp>

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <valijson/internal/uri.hpp>
#include <valijson/schema_parser.hpp>
#include <valijson/validator.hpp>

using valijson::Schema;
using valijson::SchemaParser;
using valijson::Validator;
using valijson::adapters::RapidJsonAdapter;

/**
 * Checks that JSON References are resolved to the right subschemas.
 *
 * The input is not JSON, but a sequence of choices from which valid schemas are
 * generated: a main document and up to two remote documents, with subschemas
 * that have identifiers, and that refer to each other. Each reference is
 * written in one of the ways in which the subschema can be referred to.
 *
 * Every subschema only accepts objects with its own number, so it is known
 * which subschema each reference has to be resolved to. For every reference
 * that can be reached from the root, an object is validated that follows the
 * references leading to it. It must be valid with the number of the subschema
 * that is referred to, and must not be valid with a number that is not used.
 */

namespace {

typedef rapidjson::Writer<rapidjson::StringBuffer> JsonWriter;

constexpr size_t kMaxNodes = 10;
constexpr size_t kNone = static_cast<size_t>(-1);

/// URIs that remote documents are fetched from; the main document has none
const char *const kDocumentUris[] = {"", "http://a.example/doc",
        "http://b.example/dir/doc.json"};
constexpr size_t kMaxDocuments = 3;

/// Identifiers for subschemas, other than plain names
const char *const kIds[] = {"s", "t", "d/s", "d/t", "../s", "/s", "?q",
        "http://a.example/s", "http://a.example/d/s", "http://c.example/s",
        "urn:example:s"};

const char *const kAnchors[] = {"#foo", "#bar"};

/// Names of properties, which need to be escaped in a JSON Pointer, look as if
/// they already are, or are the names of keywords
const char *const kNames[] = {"A", "%41", "%2541", "x y", "x%20y", "a/b",
        "a~1b", "~", "%d", "\"", "\xC3\xA9", "$id", "$ref", "definitions"};

/// Keywords that subschemas are added to. None of them apply to the objects
/// that are validated, so subschemas are only reached through references.
const char *const kKeywords[] = {"definitions", "properties", "dependencies",
        "items", "additionalItems"};

template<typename T, size_t N>
constexpr size_t sizeOf(const T (&)[N])
{
    return N;
}

/// Reads choices from the input; all remaining choices are 0 at the end
class Choices
{
public:
    Choices(const uint8_t *data, size_t size)
      : m_data(data), m_size(size) { }

    size_t pick(size_t count)
    {
        if (m_size == 0 || count == 0) {
            return 0;
        }
        --m_size;
        return *m_data++ % count;
    }

private:
    const uint8_t *m_data;
    size_t m_size;
};

struct Reference
{
    size_t target = kNone;
    bool nested = false;    ///< Whether the reference is within an 'allOf'
    std::string uri;
};

struct Node
{
    size_t document = 0;
    size_t parent = kNone;
    size_t resource = 0;    ///< Closest node with its own URI, or the root node
    std::string keyword;
    std::string name;       ///< Name of the property, or index in 'items'
    std::string path;       ///< JSON Pointer from the root, percent-encoded
    std::string id;
    std::optional<std::string> base; ///< Base URI, including its own identifier
    std::optional<std::string> anchor;
    size_t decoy = 0;       ///< Where to add an identifier that is not one
    bool alias = false;     ///< Whether the node only consists of a reference
    Reference references[2];
};

typedef std::vector<Node> Nodes;

std::string resolve(const std::string &base, const std::string &reference)
{
    // Resolving a URI is slow, and most of them are resolved many times
    static std::map<std::pair<std::string, std::string>, std::string> cache;
    if (cache.size() > 10000) {
        cache.clear();
    }

    const auto key = std::make_pair(base, reference);
    const auto itr = cache.find(key);
    if (itr != cache.end()) {
        return itr->second;
    }

    return cache[key] = valijson::internal::uri::resolveRelativeUri(base, reference);
}

bool isAbsolute(const std::string &uri)
{
    // None of the relative identifiers contain a colon
    return uri.find(':') != std::string::npos;
}

/// Writes a name as a reference token, as part of a URI fragment
std::string encodeToken(const std::string &name, bool encodeAll)
{
    static const char hex[] = "0123456789ABCDEF";
    std::string token;
    for (const char c : name) {
        const unsigned char byte = static_cast<unsigned char>(c);
        const bool alphanumeric = (c >= 'a' && c <= 'z') ||
                (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        if (c == '~') {
            token += "~0";
        } else if (c == '/') {
            token += "~1";
        } else if ((alphanumeric && !encodeAll) || c == '$') {
            token += c;
        } else {
            token += '%';
            token += hex[byte >> 4];
            token += hex[byte & 15];
        }
    }

    return token;
}

/// Whether a URI already identifies a document or subschema
bool isUriUsed(const Nodes &nodes, const std::string &uri)
{
    return std::find(std::begin(kDocumentUris), std::end(kDocumentUris), uri) !=
                    std::end(kDocumentUris) ||
            std::any_of(nodes.begin(), nodes.end(), [&](const Node &node) {
                return node.base == uri;
            });
}

/// Chooses an identifier, unless it is ambiguous what it would refer to
void addId(Choices &choices, const Nodes &nodes, size_t index, Node &node)
{
    const size_t choice = choices.pick(2 * (sizeOf(kIds) + sizeOf(kAnchors)));
    if (choice < sizeOf(kIds)) {
        const std::string id = kIds[choice];
        // The root of the main document may have a relative identifier, but
        // otherwise there has to be something that it is relative to
        if (!node.base && !isAbsolute(id) && index != 0) {
            return;
        }
        const std::string uri = node.base ? resolve(*node.base, id) : id;
        if (!isUriUsed(nodes, uri)) {
            node.id = id;
            node.base = uri;
            node.resource = index;
        }
    } else if (choice < sizeOf(kIds) + sizeOf(kAnchors) && node.parent != kNone) {
        const std::string anchor = kAnchors[choice - sizeOf(kIds)];
        const bool used = std::any_of(nodes.begin(), nodes.end(), [&](const Node &other) {
            return other.document == node.document &&
                    other.resource == node.resource && other.anchor == anchor;
        });
        if (!used) {
            node.id = anchor;
            node.anchor = anchor;
        }
    }
}

Nodes createNodes(Choices &choices)
{
    Nodes nodes;
    const size_t documentCount = 1 + choices.pick(kMaxDocuments);
    for (size_t i = 0; i < documentCount; ++i) {
        Node node;
        node.document = i;
        node.resource = i;
        if (i > 0) {
            node.base = kDocumentUris[i];
        }
        addId(choices, nodes, i, node);
        nodes.push_back(node);
    }

    const size_t nodeCount = documentCount + choices.pick(kMaxNodes - documentCount + 1);
    while (nodes.size() < nodeCount) {
        Node node;
        node.parent = choices.pick(nodes.size());
        const Node &parent = nodes[node.parent];
        node.keyword = kKeywords[choices.pick(sizeOf(kKeywords))];
        const size_t siblingCount = static_cast<size_t>(std::count_if(
                nodes.begin(), nodes.end(), [&](const Node &other) {
                    return other.parent == node.parent && other.keyword == node.keyword;
                }));
        const bool isArray = node.keyword == "items";
        if (isArray) {
            node.name = std::to_string(siblingCount);
        } else if (node.keyword != "additionalItems") {
            node.name = kNames[choices.pick(sizeOf(kNames))];
        }
        const bool exists = std::any_of(nodes.begin(), nodes.end(), [&](const Node &other) {
            return other.parent == node.parent && other.keyword == node.keyword &&
                    other.name == node.name;
        });
        // A dependency applies to the same object, so a reference in it could
        // lead back to the object without end
        node.alias = node.keyword != "dependencies" && choices.pick(4) == 1;
        if (exists || parent.alias) {
            // Add it to a document instead, with a name that is not used
            node.parent = choices.pick(documentCount);
            node.keyword = "definitions";
            node.name = "n" + std::to_string(nodes.size());
        }

        const Node &actualParent = nodes[node.parent];
        node.document = actualParent.document;
        node.base = actualParent.base;
        node.resource = actualParent.resource;
        node.path = actualParent.path + "/" + node.keyword;
        if (node.keyword != "additionalItems") {
            node.path += "/" + encodeToken(node.name, false);
        }
        if (!node.alias) {
            addId(choices, nodes, nodes.size(), node);
            node.decoy = choices.pick(8);
        }
        nodes.push_back(node);
    }

    return nodes;
}

/// Path from a node to one of its descendants, or itself
std::string relativePath(Choices &choices, const Nodes &nodes, size_t from, size_t to)
{
    std::string path;
    const bool encodeAll = choices.pick(4) == 1;
    while (to != from) {
        const Node &node = nodes[to];
        std::string tokens = "/" + node.keyword;
        if (node.keyword != "additionalItems") {
            tokens += "/" + encodeToken(node.name, encodeAll);
        }
        path = tokens + path;
        to = node.parent;
    }

    return path;
}

bool contains(const Nodes &nodes, size_t ancestor, size_t index)
{
    while (index != ancestor && index != kNone) {
        index = nodes[index].parent;
    }

    return index == ancestor;
}

/// Ways to write a URI, relative to a base URI
std::vector<std::string> spellings(const std::optional<std::string> &base, const std::string &uri)
{
    std::vector<std::string> candidates;
    if (isAbsolute(uri)) {
        candidates.push_back(uri);
    }
    if (base) {
        candidates.push_back(uri.substr(uri.rfind('/') + 1));
        const size_t authority = uri.find("://");
        const size_t path = authority == std::string::npos
                ? std::string::npos : uri.find('/', authority + 3);
        if (path != std::string::npos) {
            candidates.push_back(uri.substr(path));
        }
        for (const char *const id : kIds) {
            candidates.push_back(id);
        }
    }

    std::vector<std::string> result;
    for (const std::string &candidate : candidates) {
        if (!candidate.empty() && (isAbsolute(candidate)
                ? candidate == uri : base && resolve(*base, candidate) == uri)) {
            result.push_back(candidate);
        }
    }

    return result;
}

/// Chooses how to refer to a node; the result is empty if that is not possible
std::string createReference(Choices &choices, const Nodes &nodes, size_t source, size_t target)
{
    const Node &from = nodes[source];
    const Node &to = nodes[target];
    std::vector<std::string> references;

    const auto addAll = [&](const std::string &uri, const std::string &fragment) {
        for (const std::string &spelling : spellings(from.base, uri)) {
            references.push_back(spelling + fragment);
        }
    };

    if (from.document == to.document) {
        if (contains(nodes, from.resource, target)) {
            references.push_back("#" + relativePath(choices, nodes, from.resource, target));
        }
        if (to.anchor && from.resource == to.resource) {
            references.push_back(*to.anchor);
        }
        if (to.anchor && to.base) {
            addAll(*to.base, *to.anchor);
        }
        for (size_t i = target; i != kNone; i = nodes[i].parent) {
            if (nodes[i].resource == i && nodes[i].base) {
                const std::string path = relativePath(choices, nodes, i, target);
                addAll(*nodes[i].base, path.empty() && choices.pick(2) ? "" : "#" + path);
            }
        }
    } else {
        // Identifiers in documents that have not been fetched are not known
        const std::string path = relativePath(choices, nodes, to.document, target);
        if (to.document > 0) {
            addAll(kDocumentUris[to.document], "#" + path);
            if (to.anchor && to.resource == to.document && nodes[to.document].id.empty()) {
                addAll(kDocumentUris[to.document], *to.anchor);
            }
        } else if (nodes[0].base && isAbsolute(*nodes[0].base)) {
            addAll(*nodes[0].base, "#" + path);
        }
    }

    return references.empty() ? "" : references[choices.pick(references.size())];
}

void createReferences(Choices &choices, Nodes &nodes)
{
    // The main document may also only consist of a reference to a document
    const bool isRootUsed = std::any_of(nodes.begin(), nodes.end(),
            [](const Node &node) { return node.parent == 0; });
    if (!isRootUsed && nodes.size() > 1 && nodes[0].id.empty()) {
        nodes[0].alias = choices.pick(2) == 1;
    }

    for (size_t i = 0; i < nodes.size(); ++i) {
        Node &node = nodes[i];
        for (Reference &reference : node.references) {
            size_t target = choices.pick(nodes.size());
            if (node.alias && nodes[target].alias && target >= i) {
                // Prevent cycles that only consist of references
                target = i == 0 ? 1 : 0;
                if (nodes[target].alias) {
                    target = kNone;
                }
            }
            if (target == kNone) {
                continue;
            }
            reference.uri = createReference(choices, nodes, i, target);
            reference.nested = !node.alias && choices.pick(4) == 1;
            if (!reference.uri.empty()) {
                reference.target = target;
            }
        }
        if (node.alias && node.references[0].target == kNone) {
            node.alias = false;
        }
    }
}

/// Follows nodes that only consist of a reference
size_t followAliases(const Nodes &nodes, size_t index)
{
    while (nodes[index].alias) {
        index = nodes[index].references[0].target;
    }

    return index;
}

void writeString(JsonWriter &writer, const std::string &value)
{
    writer.String(value.data(), static_cast<rapidjson::SizeType>(value.size()));
}

void writeReference(JsonWriter &writer, const std::string &uri)
{
    writer.StartObject();
    writer.Key("$ref");
    writeString(writer, uri);
    writer.EndObject();
}

/// Writes values with identifiers that are not in the location of a schema
void writeDecoy(JsonWriter &writer, const Nodes &nodes, const char *idKeyword)
{
    writer.Key("default");
    writer.StartArray();
    for (const Node &node : nodes) {
        if (!node.id.empty()) {
            writer.StartObject();
            writer.Key(idKeyword);
            writeString(writer, node.anchor ? *node.anchor : *node.base);
            writer.EndObject();
        }
    }
    writer.EndArray();
}

void writeNode(JsonWriter &writer, const Nodes &nodes, size_t index, const char *idKeyword)
{
    const Node &node = nodes[index];
    if (node.alias) {
        writeReference(writer, node.references[0].uri);
        return;
    }

    static const char *const properties[] = {"first", "second"};

    writer.StartObject();
    if (node.decoy == 1) {
        writeDecoy(writer, nodes, idKeyword);
    }
    if (!node.id.empty()) {
        writer.Key(idKeyword);
        writeString(writer, node.id);
    }
    writer.Key("required");
    writer.StartArray();
    writer.String("number");
    writer.EndArray();

    for (const char *const keyword : kKeywords) {
        const bool isProperties = keyword == std::string("properties");
        const bool isArray = keyword == std::string("items");
        const bool isSchema = keyword == std::string("additionalItems");
        const bool hasChildren = std::any_of(nodes.begin(), nodes.end(), [&](const Node &child) {
            return child.parent == index && child.keyword == keyword;
        });
        if (!isProperties && !hasChildren) {
            continue;
        }

        writer.Key(keyword);
        if (isArray) {
            writer.StartArray();
        } else if (!isSchema) {
            writer.StartObject();
        }
        if (isProperties) {
            writer.Key("number");
            writer.StartObject();
            writer.Key("enum");
            writer.StartArray();
            writer.Uint64(index);
            writer.EndArray();
            writer.EndObject();
            for (size_t i = 0; i < 2; ++i) {
                const Reference &reference = node.references[i];
                if (reference.target == kNone) {
                    continue;
                }
                writer.Key(properties[i]);
                if (reference.nested) {
                    writer.StartObject();
                    writer.Key("allOf");
                    writer.StartArray();
                }
                writeReference(writer, reference.uri);
                if (reference.nested) {
                    writer.EndArray();
                    writer.EndObject();
                }
            }
        }
        for (size_t i = 0; i < nodes.size(); ++i) {
            if (nodes[i].parent == index && nodes[i].keyword == keyword) {
                if (!isArray && !isSchema) {
                    writeString(writer, nodes[i].name);
                }
                writeNode(writer, nodes, i, idKeyword);
            }
        }
        if (isArray) {
            writer.EndArray();
        } else if (!isSchema) {
            writer.EndObject();
        }
    }
    if (node.decoy == 2) {
        writeDecoy(writer, nodes, idKeyword);
    }
    writer.EndObject();
}

/// References that lead to a node, starting from the root
struct Step
{
    size_t node;
    size_t reference;
};

std::string createInstance(const std::vector<Step> &steps, size_t number)
{
    std::string json;
    for (const Step &step : steps) {
        json += "{\"number\":" + std::to_string(step.node) +
                (step.reference == 0 ? ",\"first\":" : ",\"second\":");
    }
    json += "{\"number\":" + std::to_string(number) + "}";
    json.append(steps.size(), '}');
    return json;
}

[[noreturn]] void fail(const std::vector<std::string> &documents, SchemaParser::Version version,
        const std::string &message)
{
    std::fprintf(stderr, "%s\n", message.c_str());
    std::fprintf(stderr, "Draft %s\n", version == SchemaParser::kDraft4 ? "4" :
            version == SchemaParser::kDraft6 ? "6" : "7");
    for (size_t i = 0; i < documents.size(); ++i) {
        std::fprintf(stderr, "%s: %s\n", i == 0 ? "Schema" : kDocumentUris[i],
                documents[i].c_str());
    }
    std::abort();
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    Choices choices(data, size);

    static const SchemaParser::Version versions[] = {
            SchemaParser::kDraft7, SchemaParser::kDraft6, SchemaParser::kDraft4};
    const SchemaParser::Version version = versions[choices.pick(sizeOf(versions))];
    const char *const idKeyword = version == SchemaParser::kDraft4 ? "id" : "$id";

    Nodes nodes = createNodes(choices);
    createReferences(choices, nodes);

    std::vector<std::string> documents;
    for (size_t i = 0; i < nodes.size() && nodes[i].parent == kNone; ++i) {
        rapidjson::StringBuffer buffer;
        JsonWriter writer(buffer);
        writeNode(writer, nodes, i, idKeyword);
        documents.emplace_back(buffer.GetString(), buffer.GetSize());
    }

    std::map<std::string, size_t> documentUris;
    for (size_t i = 1; i < documents.size(); ++i) {
        documentUris[kDocumentUris[i]] = i;
    }
    if (nodes[0].base) {
        documentUris[*nodes[0].base] = 0;
    }

    const auto fetchDocument = [&](const std::string &uri) -> const rapidjson::Document * {
        const auto itr = documentUris.find(uri);
        if (itr == documentUris.end()) {
            fail(documents, version, "Unexpected document fetched: " + uri);
        }
        auto *document = new rapidjson::Document();
        document->Parse(documents[itr->second].data(), documents[itr->second].size());
        return document;
    };
    const auto freeDocument = [](const rapidjson::Document *document) {
        delete document;
    };

    rapidjson::Document document;
    document.Parse(documents[0].data(), documents[0].size());

    Schema schema;
    try {
        SchemaParser parser(version);
        parser.populateSchema(RapidJsonAdapter(document), schema, fetchDocument, freeDocument);
    } catch (const std::exception &e) {
        fail(documents, version, std::string("Schema rejected: ") + e.what());
    }

    const auto check = [&](const std::string &json, bool expected) {
        rapidjson::Document instance;
        instance.Parse(json.data(), json.size());
        Validator validator;
        if (validator.validate(schema, RapidJsonAdapter(instance), nullptr) != expected) {
            fail(documents, version, (expected ? "Should be valid: " : "Should be invalid: ") + json);
        }
    };

    // Follow every reference that can be reached, by the shortest way
    std::map<size_t, std::vector<Step>> paths;
    std::vector<size_t> queue;
    const size_t root = followAliases(nodes, 0);
    paths[root];
    queue.push_back(root);
    check(createInstance({}, root), true);
    check(createInstance({}, nodes.size()), false);
    for (size_t i = 0; i < queue.size(); ++i) {
        const size_t source = queue[i];
        for (size_t j = 0; j < 2; ++j) {
            if (nodes[source].references[j].target == kNone) {
                continue;
            }
            const size_t target = followAliases(nodes, nodes[source].references[j].target);
            std::vector<Step> steps = paths[source];
            steps.push_back({source, j});
            check(createInstance(steps, target), true);
            check(createInstance(steps, nodes.size()), false);
            if (paths.find(target) == paths.end()) {
                paths[target] = steps;
                queue.push_back(target);
            }
        }
    }

    return 0;
}
