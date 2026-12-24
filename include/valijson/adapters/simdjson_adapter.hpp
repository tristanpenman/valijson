/**
 * @file
 *
 * @brief   Adapter implementation for the simdjson DOM parser library.
 *
 * Include this file in your program to enable support for simdjson.
 *
 * This file defines the following classes (not in this order):
 *  - SimdJsonAdapter
 *  - SimdJsonArray
 *  - SimdJsonArrayValueIterator
 *  - SimdJsonDocument
 *  - SimdJsonFrozenValue
 *  - SimdJsonObject
 *  - SimdJsonObjectMember
 *  - SimdJsonObjectMemberIterator
 *  - SimdJsonValue
 *
 * Due to the dependencies that exist between these classes, the ordering of
 * class declarations and definitions may be a bit confusing. The best place to
 * start is SimdJsonAdapter. This class definition is actually very small,
 * since most of the functionality is inherited from the BasicAdapter class.
 * Most of the classes in this file are provided as template arguments to the
 * inherited BasicAdapter class.
 *
 * simdjson DOM values refer to storage owned by their parser. The parser must
 * outlive all adapters and iterators referring to its values, and parsing again
 * invalidates those references. SimdJsonDocument owns a parser and its root.
 */

#pragma once

#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <simdjson.h>
#include <valijson/exceptions.hpp>
#include <valijson/internal/adapter.hpp>
#include <valijson/internal/basic_adapter.hpp>
#include <valijson/internal/frozen_value.hpp>

namespace valijson {
namespace internal {

/// Return the number of children of a DOM array or object.
template <typename Container>
size_t simdjsonContainerSize(const Container &container)
{
    // simdjson saturates size() at 0xFFFFFF, so count larger containers
    constexpr size_t kSaturatedSize = 0xFFFFFF;
    const size_t size = container.size();
    if (size < kSaturatedSize) {
        return size;
    }
    return static_cast<size_t>(std::distance(container.begin(), container.end()));
}

} // namespace internal

namespace adapters {

/**
 * @brief   Owns the parser backing a DOM root.
 *
 * Parsing again invalidates existing adapters and iterators. A failed parse
 * leaves the document without a valid root.
 */
class SimdJsonDocument
{
  public:
    SimdJsonDocument() = default;
    SimdJsonDocument(const SimdJsonDocument &) = delete;
    SimdJsonDocument &operator=(const SimdJsonDocument &) = delete;

    /// Move a document. DOM values refer to the parser's document, so the
    /// root is looked up again and the moved-from document becomes invalid.
    SimdJsonDocument(SimdJsonDocument &&other) noexcept
        : m_parser(std::move(other.m_parser)), m_valid(other.m_valid)
    {
        other.m_valid = false;
    }

    SimdJsonDocument &operator=(SimdJsonDocument &&other) noexcept
    {
        m_parser = std::move(other.m_parser);
        m_valid = other.m_valid;
        other.m_valid = false;
        return *this;
    }

    /// Parse a JSON document and return the simdjson error code.
    simdjson::error_code parse(const std::string &json)
    {
        return setRoot(m_parser.parse(json));
    }

    /**
     * @brief   Parse a padded JSON document and return the simdjson error code.
     *
     * Unlike parse(const std::string &), this does not copy the document when
     * the string has too little capacity for simdjson's padding. A
     * simdjson::padded_string converts to padded_string_view.
     */
    simdjson::error_code parse(const simdjson::padded_string_view &json)
    {
        return setRoot(m_parser.parse(json));
    }

    /// Load and parse a JSON file and return the simdjson error code.
    simdjson::error_code load(const std::string &path)
    {
        return setRoot(m_parser.load(path));
    }

    /// Return whether the most recent parse succeeded.
    bool valid() const
    {
        return m_valid;
    }

    /// Return the parsed root, or report an error if no valid root exists.
    simdjson::dom::element root() const
    {
        if (!m_valid) {
            throwRuntimeError("SimdJsonDocument has no parsed root.");
        }
        return m_parser.doc.root();
    }

  private:
    simdjson::error_code
    setRoot(simdjson::simdjson_result<simdjson::dom::element> result)
    {
        const auto error = result.error();
        m_valid = error == simdjson::SUCCESS;
        return error;
    }

    simdjson::dom::parser m_parser;
    bool m_valid = false;
};

class SimdJsonAdapter;
class SimdJsonArrayValueIterator;
class SimdJsonObjectMemberIterator;

typedef std::pair<std::string, SimdJsonAdapter> SimdJsonObjectMember;

/**
 * @brief  Light weight wrapper for a simdjson array value.
 *
 * This class is light weight wrapper for a simdjson array. It provides a
 * minimum set of container functions and typedefs that allow it to be used as
 * an iterable container.
 *
 * The default instance represents an empty array. Other instances refer to
 * parser-owned storage and do not extend its lifetime.
 */
class SimdJsonArray
{
  public:
    typedef SimdJsonArrayValueIterator const_iterator;
    typedef SimdJsonArrayValueIterator iterator;

    /// Construct a wrapper for an empty array.
    SimdJsonArray() = default;

    /// Construct a wrapper for a simdjson array.
    explicit SimdJsonArray(simdjson::dom::array value) : m_value(value) {}

    /// Return an iterator for the first element.
    iterator begin() const;

    /// Return an iterator for one past the last element.
    iterator end() const;

    /// Return the number of elements in the array.
    size_t size() const
    {
        return m_value ? internal::simdjsonContainerSize(*m_value) : 0;
    }

  private:
    std::optional<simdjson::dom::array> m_value;
};

/**
 * @brief  Light weight wrapper for a simdjson object.
 *
 * This class is light weight wrapper for a simdjson object. It provides a
 * minimum set of container functions and typedefs that allow it to be used as
 * an iterable container.
 *
 * The default instance represents an empty object. Other instances refer to
 * parser-owned storage and do not extend its lifetime.
 */
class SimdJsonObject
{
  public:
    typedef SimdJsonObjectMemberIterator const_iterator;
    typedef SimdJsonObjectMemberIterator iterator;

    /// Construct a wrapper for an empty object.
    SimdJsonObject() = default;

    /// Construct a wrapper for a simdjson object.
    explicit SimdJsonObject(simdjson::dom::object value) : m_value(value) {}

    /// Return an iterator for the first member.
    iterator begin() const;

    /// Return an iterator for one past the last member.
    iterator end() const;

    /**
     * @brief   Return an iterator for the object member with the specified
     *          property name.
     *
     * If an object member with the specified name does not exist, the iterator
     * returned will be the same as the iterator returned by the end() function.
     *
     * @param   propertyName  property name to search for
     */
    iterator find(const std::string &propertyName) const;

    /// Return the number of members in the object.
    size_t size() const
    {
        return m_value ? internal::simdjsonContainerSize(*m_value) : 0;
    }

  private:
    std::optional<simdjson::dom::object> m_value;
};

/**
 * @brief   Stores an independent copy of a simdjson value.
 *
 * This class allows a simdjson value to be stored independent of its original
 * document. simdjson DOM values refer to storage owned by their parser, so the
 * value is serialized and parsed into a document owned by the frozen value.
 * Clones share the immutable document.
 *
 * @see FrozenValue
 */
class SimdJsonFrozenValue : public FrozenValue
{
  public:
    /**
     * @brief  Make a copy of a simdjson value
     *
     * @param  json  serialized simdjson value to be stored
     */
    explicit SimdJsonFrozenValue(const std::string &json);

    FrozenValue *clone() const override
    {
        return new SimdJsonFrozenValue(*this);
    }

    bool equalTo(const Adapter &other, bool strict) const override;

  private:
    /// Stored simdjson document, shared by clones
    std::shared_ptr<const SimdJsonDocument> m_document;
};

/**
 * @brief   Light weight wrapper for a simdjson value.
 *
 * This class is passed as an argument to the BasicAdapter template class,
 * and is used to provide access to a simdjson value. This class is responsible
 * for the mechanics of actually reading a simdjson value, whereas the
 * BasicAdapter class is responsible for the semantics of type comparisons
 * and conversions.
 *
 * The functions that need to be provided by this class are defined implicitly
 * by the implementation of the BasicAdapter template class.
 *
 * The default instance represents an empty object. Other instances refer to
 * parser-owned storage and do not extend its lifetime.
 *
 * @see BasicAdapter
 */
class SimdJsonValue
{
  public:
    /// Construct a wrapper for an empty object
    SimdJsonValue() = default;

    /// Construct a wrapper for a specific simdjson value
    explicit SimdJsonValue(simdjson::dom::element value) : m_value(value) {}

    /**
     * @brief   Create a new SimdJsonFrozenValue instance that contains the
     *          value referenced by this SimdJsonValue instance.
     *
     * @returns pointer to a new SimdJsonFrozenValue instance, belonging to the
     *          caller.
     */
    FrozenValue *freeze() const
    {
        return new SimdJsonFrozenValue(m_value ? simdjson::to_string(*m_value)
                                               : "{}");
    }

    /**
     * @brief   Optionally return a SimdJsonArray instance.
     *
     * If the referenced simdjson value is an array, this function will return
     * a std::optional containing a SimdJsonArray instance referencing the
     * array.
     *
     * Otherwise it will return an empty optional.
     */
    std::optional<SimdJsonArray> getArrayOptional() const
    {
        simdjson::dom::array value;
        if (m_value &&
            m_value->get_array().get(value) == simdjson::SUCCESS) {
            return SimdJsonArray(value);
        }

        return {};
    }

    /**
     * @brief   Retrieve the number of elements in the array
     *
     * If the referenced simdjson value is an array, this function will
     * retrieve the number of elements in the array and store it in the output
     * variable provided.
     *
     * @param   result  reference to size_t to set with result
     *
     * @returns true if the number of elements was retrieved, false otherwise.
     */
    bool getArraySize(size_t &result) const
    {
        const auto value = getArrayOptional();
        if (!value) {
            return false;
        }

        result = value->size();
        return true;
    }

    bool getBool(bool &result) const
    {
        return m_value &&
               m_value->get_bool().get(result) == simdjson::SUCCESS;
    }

    bool getDouble(double &result) const
    {
        return m_value && isDouble() &&
               m_value->get_double().get(result) == simdjson::SUCCESS;
    }

    bool getInteger(int64_t &result) const
    {
        return m_value &&
               m_value->get_int64().get(result) == simdjson::SUCCESS;
    }

    /**
     * @brief   Optionally return a SimdJsonObject instance.
     *
     * If the referenced simdjson value is an object, this function will return
     * a std::optional containing a SimdJsonObject instance referencing the
     * object.
     *
     * Otherwise it will return an empty optional.
     */
    std::optional<SimdJsonObject> getObjectOptional() const
    {
        if (!m_value) {
            return SimdJsonObject();
        }

        simdjson::dom::object value;
        if (m_value->get_object().get(value) == simdjson::SUCCESS) {
            return SimdJsonObject(value);
        }

        return {};
    }

    /**
     * @brief   Retrieve the number of members in the object
     *
     * If the referenced simdjson value is an object, this function will
     * retrieve the number of members in the object and store it in the output
     * variable provided.
     *
     * @param   result  reference to size_t to set with result
     *
     * @returns true if the number of members was retrieved, false otherwise.
     */
    bool getObjectSize(size_t &result) const
    {
        const auto value = getObjectOptional();
        if (!value) {
            return false;
        }

        result = value->size();
        return true;
    }

    bool getString(std::string &result) const
    {
        std::string_view value;
        if (!m_value ||
            m_value->get_string().get(value) != simdjson::SUCCESS) {
            return false;
        }

        result.assign(value.data(), value.size());
        return true;
    }

    static bool hasStrictTypes()
    {
        return true;
    }

    bool isArray() const
    {
        return m_value && m_value->is_array();
    }

    bool isBool() const
    {
        return m_value && m_value->is_bool();
    }

    bool isDouble() const
    {
        // simdjson stores only integers above INT64_MAX as UINT64. They do
        // not fit int64_t, so they are exposed as doubles.
        return m_value &&
               (m_value->type() == simdjson::dom::element_type::DOUBLE ||
                m_value->type() == simdjson::dom::element_type::UINT64);
    }

    bool isInteger() const
    {
        return m_value &&
               m_value->type() == simdjson::dom::element_type::INT64;
    }

    bool isNull() const
    {
        return m_value && m_value->is_null();
    }

    bool isNumber() const
    {
        return isInteger() || isDouble();
    }

    bool isObject() const
    {
        return !m_value || m_value->is_object();
    }

    bool isString() const
    {
        return m_value && m_value->is_string();
    }

  private:
    /// Contained simdjson value, or no value for the empty object
    std::optional<simdjson::dom::element> m_value;
};

/**
 * @brief   An implementation of the Adapter interface supporting simdjson.
 *
 * This class is defined in terms of the BasicAdapter template class, which
 * helps to ensure that all of the Adapter implementations behave consistently.
 *
 * The underlying parser must outlive the adapter.
 *
 * @see Adapter
 * @see BasicAdapter
 */
class SimdJsonAdapter
    : public BasicAdapter<SimdJsonAdapter, SimdJsonArray, SimdJsonObjectMember,
                          SimdJsonObject, SimdJsonValue>
{
  public:
    /// Construct a SimdJsonAdapter that contains an empty object
    SimdJsonAdapter() = default;

    /// Construct a SimdJsonAdapter containing a specific simdjson value
    explicit SimdJsonAdapter(simdjson::dom::element value)
        : BasicAdapter(SimdJsonValue(value))
    {
    }

    /// Construct a SimdJsonAdapter containing the root of a parsed document
    explicit SimdJsonAdapter(const SimdJsonDocument &document)
        : SimdJsonAdapter(document.root())
    {
    }

    // deleted to avoid holding references to a temporary document's parser
    explicit SimdJsonAdapter(SimdJsonDocument &&) = delete;
};

/**
 * @brief   Class for iterating over values held in a JSON array.
 *
 * This class provides a JSON array iterator that dereferences as an instance of
 * SimdJsonAdapter representing a value stored in the array.
 *
 * simdjson DOM iterators are forward only, so decrementing walks the array
 * from its first element.
 *
 * @see SimdJsonArray
 */
class SimdJsonArrayValueIterator
{
  public:
    using iterator_category = std::bidirectional_iterator_tag;
    using value_type = SimdJsonAdapter;
    using difference_type = std::ptrdiff_t;
    using pointer = SimdJsonAdapter *;
    using reference = SimdJsonAdapter;

    /// Construct an iterator for an empty array
    SimdJsonArrayValueIterator() = default;

    /**
     * @brief   Construct a new SimdJsonArrayValueIterator using existing
     *          simdjson iterators.
     *
     * @param   begin    iterator for the first element of the array
     * @param   current  iterator for the current element
     */
    SimdJsonArrayValueIterator(simdjson::dom::array::iterator begin,
                               simdjson::dom::array::iterator current)
        : m_begin(begin), m_current(current)
    {
    }

    /// Returns a SimdJsonAdapter that contains the value of the current
    /// element.
    SimdJsonAdapter operator*() const
    {
        return SimdJsonAdapter(*m_current);
    }

    DerefProxy<SimdJsonAdapter> operator->() const
    {
        return DerefProxy<SimdJsonAdapter>(**this);
    }

    /**
     * @brief   Compare this iterator against another iterator.
     *
     * Note that this directly compares the iterators, not the underlying
     * values, and assumes that two identical iterators will point to the same
     * underlying object.
     *
     * @param   other  iterator to compare against
     *
     * @returns true if the iterators are equal, false otherwise.
     */
    bool operator==(const SimdJsonArrayValueIterator &other) const
    {
        return m_current == other.m_current;
    }

    bool operator!=(const SimdJsonArrayValueIterator &other) const
    {
        return !(*this == other);
    }

    SimdJsonArrayValueIterator &operator++()
    {
        ++m_current;

        return *this;
    }

    SimdJsonArrayValueIterator operator++(int)
    {
        SimdJsonArrayValueIterator iterator_pre(*this);
        ++(*this);
        return iterator_pre;
    }

    SimdJsonArrayValueIterator &operator--()
    {
        auto it = m_begin;
        auto next = it;
        while (++next != m_current) {
            ++it;
        }
        m_current = it;

        return *this;
    }

    void advance(std::ptrdiff_t n)
    {
        for (; n > 0; --n) {
            ++(*this);
        }
        for (; n < 0; ++n) {
            --(*this);
        }
    }

  private:
    /// Iterator for the first element, used for decrementing
    simdjson::dom::array::iterator m_begin;

    /// Iterator for the current element
    simdjson::dom::array::iterator m_current;
};

/**
 * @brief   Class for iterating over the members belonging to a JSON object.
 *
 * This class provides a JSON object iterator that dereferences as an instance
 * of SimdJsonObjectMember representing one of the members of the object.
 *
 * simdjson DOM iterators are forward only, so decrementing walks the object
 * from its first member.
 *
 * @see SimdJsonObject
 * @see SimdJsonObjectMember
 */
class SimdJsonObjectMemberIterator
{
  public:
    using iterator_category = std::bidirectional_iterator_tag;
    using value_type = SimdJsonObjectMember;
    using difference_type = std::ptrdiff_t;
    using pointer = SimdJsonObjectMember *;
    using reference = SimdJsonObjectMember;

    /// Construct an iterator for an empty object
    SimdJsonObjectMemberIterator() = default;

    /**
     * @brief   Construct an iterator from simdjson iterators.
     *
     * @param   begin    iterator for the first member of the object
     * @param   current  iterator for the current member
     */
    SimdJsonObjectMemberIterator(simdjson::dom::object::iterator begin,
                                 simdjson::dom::object::iterator current)
        : m_begin(begin), m_current(current)
    {
    }

    /**
     * @brief   Returns a SimdJsonObjectMember that contains the key and value
     *          belonging to the object member identified by the iterator.
     */
    SimdJsonObjectMember operator*() const
    {
        const auto key = m_current.key();
        return SimdJsonObjectMember(std::string(key.data(), key.size()),
                                    SimdJsonAdapter(m_current.value()));
    }

    DerefProxy<SimdJsonObjectMember> operator->() const
    {
        return DerefProxy<SimdJsonObjectMember>(**this);
    }

    /**
     * @brief   Compare this iterator with another iterator.
     *
     * Note that this directly compares the iterators, not the underlying
     * values, and assumes that two identical iterators will point to the same
     * underlying object.
     *
     * @param   other  Iterator to compare with
     *
     * @returns true if the underlying iterators are equal, false otherwise
     */
    bool operator==(const SimdJsonObjectMemberIterator &other) const
    {
        return m_current == other.m_current;
    }

    bool operator!=(const SimdJsonObjectMemberIterator &other) const
    {
        return !(*this == other);
    }

    SimdJsonObjectMemberIterator &operator++()
    {
        ++m_current;

        return *this;
    }

    SimdJsonObjectMemberIterator operator++(int)
    {
        SimdJsonObjectMemberIterator iterator_pre(*this);
        ++(*this);
        return iterator_pre;
    }

    SimdJsonObjectMemberIterator &operator--()
    {
        auto it = m_begin;
        auto next = it;
        while (++next != m_current) {
            ++it;
        }
        m_current = it;

        return *this;
    }

  private:
    /// Iterator for the first member, used for decrementing
    simdjson::dom::object::iterator m_begin;

    /// Iterator for the current member
    simdjson::dom::object::iterator m_current;
};

/// Specialisation of the AdapterTraits template struct for SimdJsonAdapter.
template <>
struct AdapterTraits<valijson::adapters::SimdJsonAdapter>
{
    typedef SimdJsonDocument DocumentType;

    static std::string adapterName()
    {
        return "SimdJsonAdapter";
    }
};

inline SimdJsonFrozenValue::SimdJsonFrozenValue(const std::string &json)
{
    auto document = std::make_shared<SimdJsonDocument>();
    if (document->parse(json) != simdjson::SUCCESS) {
        throwRuntimeError("Unable to parse frozen simdjson value.");
    }
    m_document = std::move(document);
}

inline bool SimdJsonFrozenValue::equalTo(const Adapter &other,
                                         bool strict) const
{
    return SimdJsonAdapter(*m_document).equalTo(other, strict);
}

// Empty wrappers return value-initialized iterators, which compare equal.

inline SimdJsonArrayValueIterator SimdJsonArray::begin() const
{
    return m_value ? iterator(m_value->begin(), m_value->begin()) : iterator();
}

inline SimdJsonArrayValueIterator SimdJsonArray::end() const
{
    return m_value ? iterator(m_value->begin(), m_value->end()) : iterator();
}

inline SimdJsonObjectMemberIterator SimdJsonObject::begin() const
{
    return m_value ? iterator(m_value->begin(), m_value->begin()) : iterator();
}

inline SimdJsonObjectMemberIterator SimdJsonObject::end() const
{
    return m_value ? iterator(m_value->begin(), m_value->end()) : iterator();
}

inline SimdJsonObjectMemberIterator
SimdJsonObject::find(const std::string &propertyName) const
{
    if (!m_value) {
        return end();
    }

    const auto last = m_value->end();
    auto it = m_value->begin();
    while (it != last && !it.key_equals(propertyName)) {
        ++it;
    }

    return iterator(m_value->begin(), it);
}

} // namespace adapters
} // namespace valijson