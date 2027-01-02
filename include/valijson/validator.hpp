#pragma once

#include <valijson/schema.hpp>
#include <valijson/validation_visitor.hpp>

namespace valijson {

class Schema;
class ValidationResults;


/**
 * @brief   Class that provides validation functionality.
 *
 * @tparam  RegexEngine regular expression engine used for pattern constraint validation.

 */
template <typename RegexEngine>
class ValidatorT
{
public:
    enum TypeCheckingMode
    {
        kStrongTypes,
        kWeakTypes
    };

    enum DateTimeMode
    {
        kStrictDateTime,
        kPermissiveDateTime
    };

    enum NumberMode
    {
        kStrictNumbers,
        kPermissiveNumbers
    };

    /// Default limit on the nesting depth of documents, see setMaxDepth()
    static constexpr size_t kDefaultMaxDepth = 256;

    /**
     * @brief  Construct a Validator that uses strong type checking by default
     */
    ValidatorT()
      : strictTypes(true)
      , strictDateTime(true)
      , strictNumbers(false)
      , maxDepth(kDefaultMaxDepth)
    { }

    /**
     * @brief  Construct a Validator with the specified validation modes
     *
     * @param  typeCheckingMode  choice of strong or weak type checking
     * @param  dateTimeMode      choice of strict or permissive date/time formats
     * @param  numberMode        whether non-finite values satisfy the number type
     */
    ValidatorT(TypeCheckingMode typeCheckingMode, DateTimeMode dateTimeMode = kStrictDateTime,
               NumberMode numberMode = kPermissiveNumbers)
      : strictTypes(typeCheckingMode == kStrongTypes)
      , strictDateTime(dateTimeMode == kStrictDateTime)
      , strictNumbers(numberMode == kStrictNumbers)
      , maxDepth(kDefaultMaxDepth)
    { }

    /**
     * @brief  Set the limit on the nesting depth of documents
     *
     * Validation is recursive, so a deeply nested document could otherwise
     * overflow the stack. A document fails to validate if the schema applies
     * to a value that is nested in more than this number of arrays and
     * objects. Values that the schema does not apply to are not checked.
     *
     * The stack space needed for each level depends on the schema, the
     * compiler and its options. Use a lower limit for threads with a small
     * stack.
     *
     * @param  depth  Maximum number of arrays and objects a value may be
     *                nested in
     */
    void setMaxDepth(size_t depth)
    {
        maxDepth = depth;
    }

    /**
     * @brief  Validate a JSON document and optionally return the results.
     *
     * When a ValidationResults object is provided via the \c results parameter,
     * validation will be performed against each constraint defined by the
     * schema, even if validation fails for some or all constraints.
     *
     * If a pointer to a ValidationResults instance is not provided, validation
     * will only continue for as long as the constraints are validated
     * successfully.
     *
     * @param  schema   The schema to validate against
     * @param  target   A rapidjson::Value to be validated
     *
     * @param  results  An optional pointer to a ValidationResults instance that
     *                  will be used to report validation errors
     *
     * @returns  true if validation succeeds, false otherwise
     */
    template<typename AdapterType>
    bool validate(const Subschema &schema, const AdapterType &target,
            ValidationResults *results)
    {
        detail::DepthLimit depthLimit(maxDepth);

        // Construct a ValidationVisitor to perform validation at the root level
        ValidationVisitor<AdapterType, RegexEngine> v(
                target,
                ValidationResults::Path(),
                strictTypes,
                strictDateTime,
                results,
                regexesCache,
                strictNumbers,
                &depthLimit);

        const bool validated = v.validateSchema(schema);
        if (depthLimit.exceeded) {
            if (results) {
                results->pushError(depthLimit.path, "Value exceeds the maximum nesting depth of " +
                        std::to_string(maxDepth) + ".");
            }
            return false;
        }

        return validated;
    }

private:

    /// Flag indicating that strict type comparisons should be used
    bool strictTypes;

    /// Parse date/time values strictly, according to RFC-3999
    bool strictDateTime;

    /// Require values that satisfy the number type to be finite
    bool strictNumbers;

    /// Maximum number of arrays and objects that a value may be nested in
    size_t maxDepth;

    /// Cached regex objects for pattern constraint. Key - pattern.
    std::unordered_map<std::string, RegexEngine> regexesCache;
};

/**
 * @brief   Struct that provides a default Regular Expression Engine using std::regex
 */
struct DefaultRegexEngine
{
    DefaultRegexEngine(const std::string& pattern)
      : regex(pattern) { }

    static bool search(const std::string& s, const DefaultRegexEngine& r)
    {
        return internal::regex_search(s, r.regex);
    }

private:
    internal::regex regex;
};

using Validator = ValidatorT<DefaultRegexEngine>;

}  // namespace valijson
