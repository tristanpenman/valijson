#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <valijson/internal/date_time.hpp>
#include <valijson/internal/email.hpp>
#include <valijson/internal/hostname.hpp>
#include <valijson/internal/ip_address.hpp>
#include <valijson/internal/json_pointer.hpp>
#include <valijson/internal/regex.hpp>
#include <valijson/internal/uri.hpp>
#include <valijson/internal/uri_template.hpp>
#include <valijson/adapters/std_string_adapter.hpp>
#include <valijson/constraints/concrete_constraints.hpp>
#include <valijson/constraints/constraint_visitor.hpp>
#include <valijson/validation_results.hpp>

#include <valijson/utils/utf8_utils.hpp>

#ifdef _MSC_VER
#pragma warning( push )
#pragma warning( disable : 4702 )
#endif

namespace valijson {

class ValidationResults;

namespace detail {

template<typename AdapterType>
inline bool isDoubleAnInteger(const AdapterType &target)
{
    if (!target.isDouble()) {
        return false;
    }
    const double value = target.asDouble();
    if (!std::isfinite(value)) {
        return false;
    }
    if (value < static_cast<double>(std::numeric_limits<int64_t>::min())) {
        return false;
    }
    if (value > static_cast<double>(std::numeric_limits<int64_t>::max())) {
        return false;
    }
    double intPart = 0.0;
    return std::modf(value, &intPart) == 0.0;
}

inline bool isMultipleOfInteger(double value, int64_t divisor)
{
    if (divisor <= 0 || !std::isfinite(value) || std::trunc(value) != value) {
        return false;
    }

    // INT64_MAX rounds up to 2^63 as a double.
    const double int64LowerBound = static_cast<double>(std::numeric_limits<int64_t>::min());
    if (value >= int64LowerBound && value < -int64LowerBound) {
        return static_cast<int64_t>(value) % divisor == 0;
    }

    // Express the magnitude as an integer significand times a power of two.
    int exponent = 0;
    const double fraction = std::frexp(std::fabs(value), &exponent);
    constexpr int significandBits = std::numeric_limits<double>::digits;
    const auto significand = static_cast<uint64_t>(std::ldexp(fraction, significandBits));

    // Cancel shared factors of two. Any powers of two left in the value
    // are coprime to the remaining divisor.
    for (int shift = exponent - significandBits; shift > 0 && divisor % 2 == 0; --shift) {
        divisor /= 2;
    }
    return significand % static_cast<uint64_t>(divisor) == 0;
}

/**
 * @brief  Limit on the nesting depth of the values that are validated
 *
 * One instance is shared by all visitors that take part in a validation. A
 * value beyond the limit must never be accepted, but a failure within 'not',
 * 'if', 'anyOf' or 'contains' does not cause the document to be rejected. The
 * limit being exceeded is therefore recorded here, rather than only being
 * reported as a failure to validate.
 */
struct DepthLimit
{
    explicit DepthLimit(size_t limit)
      : maxDepth(limit) { }

    /// Record that the limit was exceeded; only the first path is kept
    void exceed(const ValidationResults::Path &valuePath)
    {
        if (!exceeded) {
            exceeded = true;
            path = valuePath;
        }
    }

    /// Number of arrays and objects that a value may be nested in
    const size_t maxDepth;

    /// Set if a value beyond the limit was found
    bool exceeded = false;

    /// Path of the first value that was found beyond the limit
    ValidationResults::Path path;
};

/**
 * @brief  Check whether a value contains values nested beyond a given depth
 *
 * The recursion is bounded by \c maxDepth.
 */
template<typename AdapterType>
bool isNestedDeeperThan(const AdapterType &value, size_t maxDepth)
{
    if (value.isArray()) {
        for (const AdapterType element : value.asArray()) {
            if (maxDepth == 0 || isNestedDeeperThan(element, maxDepth - 1)) {
                return true;
            }
        }
    } else if (value.isObject()) {
        for (const typename AdapterType::ObjectMember member : value.asObject()) {
            if (maxDepth == 0 || isNestedDeeperThan(member.second, maxDepth - 1)) {
                return true;
            }
        }
    }

    return false;
}

}  // namespace detail

/**
 * @brief   Implementation of the ConstraintVisitor interface that validates a
 *          target document
 *
 * @tparam  AdapterType  Adapter type for the target document.
 */
template<typename AdapterType, typename RegexEngine>
class ValidationVisitor: public constraints::ConstraintVisitor
{
public:

    /**
     * @brief  Construct a new validator for a given target value and path.
     *
     * @param  target       Target value to be validated
     * @param  path.        Current path for validation errors,
     *                      only used if results is set.
     * @param  strictTypes  Use strict type comparison
     * @param  results      Optional pointer to ValidationResults object, for
     *                      recording error descriptions. If this pointer is set
     *                      to nullptr, validation errors will caused validation to
     *                      stop immediately.
     * @param  regexesCache Cache of already created RegexEngine objects for pattern
     *                      constraints.
     * @param  strictNumbers Require values matching the number type to be finite.
     * @param  depthLimit   Optional pointer to the depth limit shared by all
     *                      visitors of a validation.
     * @param  depth        Number of arrays and objects that the target is
     *                      nested in, only used if depthLimit is set.
     */
    ValidationVisitor(const AdapterType &target,
                      ValidationResults::Path path,
                      const bool strictTypes,
                      const bool strictDateTime,
                      ValidationResults *results,
                      std::unordered_map<std::string, RegexEngine>& regexesCache,
                      const bool strictNumbers = false,
                      detail::DepthLimit *depthLimit = nullptr,
                      const size_t depth = 0)
      : m_target(target),
        m_path(std::move(path)),
        m_results(results),
        m_strictTypes(strictTypes),
        m_strictDateTime(strictDateTime),
        m_strictNumbers(strictNumbers),
        m_regexesCache(regexesCache),
        m_depthLimit(depthLimit),
        m_depth(depth) { }

    /**
     * @brief  Validate the target against a schema.
     *
     * When a ValidationResults object has been set via the 'results' member
     * variable, validation will proceed as long as no fatal errors occur,
     * with error descriptions added to the ValidationResults object.
     *
     * If a pointer to a ValidationResults instance is not provided, validation
     * will only continue for as long as the constraints are validated
     * successfully.
     *
     * @param   subschema  Sub-schema that the target must validate against
     *
     * @return  \c true if validation passes; \c false otherwise
     */
    bool validateSchema(const Subschema &subschema)
    {
        if (m_depthLimit && m_depth > m_depthLimit->maxDepth) {
            m_depthLimit->exceed(m_path);
            return false;
        }

        if (subschema.getAlwaysInvalid()) {
            return false;
        }

        // Wrap the validationCallback() function below so that it will be
        // passed a reference to a constraint (_1), and a reference to the
        // visitor (*this).
        Subschema::ApplyFunction fn(std::bind(validationCallback, std::placeholders::_1, std::ref(*this)));

        // Perform validation against each constraint defined in the schema
        if (m_results == nullptr) {
            // The applyStrict() function will return immediately if the
            // callback function returns false
            if (!subschema.applyStrict(fn)) {
                return false;
            }
        } else {
            // The apply() function will iterate over all constraints in the
            // schema, even if the callback function returns false. Once
            // iteration is complete, the apply() function will return true
            // only if all invocations of the callback function returned true.
            if (!subschema.apply(fn)) {
                return false;
            }
        }

        return true;
    }

    /**
     * @brief  Validate a value against an AllOfConstraint
     *
     * An allOf constraint provides a set of child schemas against which the
     * target must be validated in order for the constraint to the satisfied.
     *
     * When a ValidationResults object has been set via the 'results' member
     * variable, validation will proceed as long as no fatal errors occur,
     * with error descriptions added to the ValidationResults object.
     *
     * If a pointer to a ValidationResults instance is not provided, validation
     * will only continue for as long as the child schemas are validated
     * successfully.
     *
     * @param  constraint  Constraint that the target must validate against
     *
     * @return  \c true if validation passes; \c false otherwise
     */
    bool visit(const AllOfConstraint &constraint) override
    {
        bool validated = true;
        constraint.applyToSubschemas(
                ValidateSubschemas(m_target, m_path, true, false, *this, m_results, nullptr, &validated));

        return validated;
    }

    /**
     * @brief   Validate a value against an AnyOfConstraint
     *
     * An anyOf constraint provides a set of child schemas, any of which the
     * target may be validated against in order for the constraint to the
     * satisfied.
     *
     * Because an anyOf constraint does not require the target to validate
     * against all child schemas, if validation against a single schema fails,
     * the results will not be added to a ValidationResults object. Only if
     * validation fails for all child schemas will an error be added to the
     * ValidationResults object.
     *
     * @param   constraint  Constraint that the target must validate against
     *
     * @return  \c true if validation passes; \c false otherwise
     */
    bool visit(const AnyOfConstraint &constraint) override
    {
        unsigned int numValidated = 0;

        ValidationResults newResults;
        ValidationResults *childResults = (m_results) ? &newResults : nullptr;

        ValidationVisitor<AdapterType, RegexEngine> v(
            m_target, m_path, m_strictTypes, m_strictDateTime, childResults, m_regexesCache, m_strictNumbers,
            m_depthLimit, m_depth);

        constraint.applyToSubschemas(
                ValidateSubschemas(m_target, m_path, false, true, v, childResults, &numValidated, nullptr));

        if (numValidated == 0 && m_results) {
            ValidationResults::Error childError;
            while (childResults->popError(childError)) {
                m_results->pushError(childError);
            }
            m_results->pushError(m_path, "Failed to validate against any schemas allowed by anyOf constraint.");
        }

        return numValidated > 0;
    }

    /**
     * @brief   Validate current node using a set of 'if', 'then' and 'else' subschemas
     *
     * A conditional constraint allows a document to be validated against one of two additional
     * subschemas (specified via 'then' or 'else' properties) depending on whether the document
     * satisfies an optional subschema (specified via the 'if' property).
     *
     * @param   constraint  ConditionalConstraint that the current node must validate against
     *
     * @return  \c true if validation passes; \c false otherwise
     */
    bool visit(const ConditionalConstraint &constraint) override
    {
        ValidationResults newResults;
        ValidationResults* conditionalResults = (m_results) ? &newResults : nullptr;

        // Create a validator to evaluate the conditional
        ValidationVisitor ifValidator(m_target, m_path, m_strictTypes, m_strictDateTime, nullptr, m_regexesCache, m_strictNumbers,
            m_depthLimit, m_depth);
        ValidationVisitor thenElseValidator(m_target, m_path, m_strictTypes, m_strictDateTime, conditionalResults, m_regexesCache, m_strictNumbers,
            m_depthLimit, m_depth);

        bool validated = false;
        if (ifValidator.validateSchema(*constraint.getIfSubschema())) {
            const Subschema *thenSubschema = constraint.getThenSubschema();
            validated = thenSubschema == nullptr || thenElseValidator.validateSchema(*thenSubschema);
        } else {
            const Subschema *elseSubschema = constraint.getElseSubschema();
            validated = elseSubschema == nullptr || thenElseValidator.validateSchema(*elseSubschema);
        }

        if (!validated && m_results) {
            ValidationResults::Error conditionalError;
            while (conditionalResults->popError(conditionalError)) {
                m_results->pushError(conditionalError);
            }
            m_results->pushError(m_path, "Failed to validate against a conditional schema set by if-then-else constraints.");
        }

        return validated;
    }

    /**
     * @brief   Validate current node using a 'const' constraint
     *
     * A const constraint allows a document to be validated against a specific value.
     *
     * @param   constraint  ConstConstraint that the current node must validate against
     *
     * @return  \c true if validation passes; \f false otherwise
     */
    bool visit(const ConstConstraint &constraint) override
    {
        if (!constraint.getValue()->equalTo(m_target, m_strictTypes)) {
            if (m_results) {
                m_results->pushError(m_path, "Failed to match expected value set by 'const' constraint.");
            }
            return false;
        }

        return true;
    }

    /**
     * @brief  Validate current node using a 'contains' constraint
     *
     * A contains constraint is satisfied if the target is not an array, or if it is an array,
     * only if it contains at least one value that matches the specified schema.
     *
     * @param   constraint  ContainsConstraint that the current node must validate against
     *
     * @return  \c true if validation passes; \c false otherwise
     */
    bool visit(const ContainsConstraint &constraint) override
    {
        if ((m_strictTypes && !m_target.isArray()) || !m_target.maybeArray()) {
            return true;
        }

        const Subschema *subschema = constraint.getSubschema();
        const typename AdapterType::Array arr = m_target.asArray();

        bool validated = false;
        for (const auto &el : arr) {
            ValidationVisitor containsValidator(el, m_path, m_strictTypes, m_strictDateTime, nullptr, m_regexesCache, m_strictNumbers,
                m_depthLimit, m_depth + 1);
            if (containsValidator.validateSchema(*subschema)) {
                validated = true;
                break;
            }
        }

        if (!validated) {
            if (m_results) {
                m_results->pushError(m_path, "Failed to any values against subschema in 'contains' constraint.");
            }

            return false;
        }

        return validated;
    }

    /**
     * @brief   Validate current node against a 'dependencies' constraint
     *
     * A 'dependencies' constraint can be used to specify property-based or
     * schema-based dependencies that must be fulfilled when a particular
     * property is present in an object.
     *
     * Property-based dependencies define a set of properties that must be
     * present in addition to a particular property, whereas a schema-based
     * dependency defines an additional schema that the current document must
     * validate against.
     *
     * @param   constraint  DependenciesConstraint that the current node
     *                      must validate against
     *
     * @return  \c true if validation passes; \c false otherwise
     */
    bool visit(const DependenciesConstraint &constraint) override
    {
        // Ignore non-objects
        if ((m_strictTypes && !m_target.isObject()) || (!m_target.maybeObject())) {
            return true;
        }

        // Object to be validated
        const typename AdapterType::Object object = m_target.asObject();

        // Cleared if validation fails
        bool validated = true;

        // Iterate over all dependent properties defined by this constraint,
        // invoking the DependentPropertyValidator functor once for each
        // set of dependent properties
        constraint.applyToPropertyDependencies(ValidatePropertyDependencies(object, m_path, m_results, &validated));
        if (!m_results && !validated) {
            return false;
        }

        // Iterate over all dependent schemas defined by this constraint,
        // invoking the DependentSchemaValidator function once for each schema
        // that must be validated if a given property is present
        constraint.applyToSchemaDependencies(ValidateSchemaDependencies(
                object, m_path, *this, m_results, &validated));
        if (!m_results && !validated) {
            return false;
        }

        return validated;
    }

    /**
     * @brief   Validate current node against an EnumConstraint
     *
     * Validation succeeds if the target is equal to one of the values provided
     * by the EnumConstraint.
     *
     * @param   constraint  Constraint that the target must validate against
     *
     * @return  \c true if validation succeeds; \c false otherwise
     */
    bool visit(const EnumConstraint &constraint) override
    {
        unsigned int numValidated = 0;
        constraint.applyToValues(
                ValidateEquality(m_target, m_path, false, true, m_strictTypes, nullptr, &numValidated));

        if (numValidated == 0) {
            if (m_results) {
                m_results->pushError(m_path, "Failed to match against any enum values.");
            }

            return false;
        }

        return numValidated > 0;
    }

    /**
     * @brief    Validate current node against a FormatConstraint
     *
     * @param    constraint  Constraint that the target must validate against
     *
     * @return   \c true if validation succeeds; \c false otherwise
     */
    bool visit(const FormatConstraint &constraint) override
    {
        //
        // Don't attempt to cast validate the format constraint unless the
        // target value is known to be a string. Drafts 4-7 of the spec
        // suggest that 'format' should be treated as an annotation rather
        // than an assertion, however this is not guaranteed. Given that we
        // have been treating it as an assertion here, failing quietly on
        // non-string values seems like the right thing to do, to avoid
        // this throwing an exception.
        //
        // Schemas that need tighter validation around 'format' constraints
        // should generally pair it with a 'type' constraint.
        //
        // Reference:
        // https://json-schema.org/understanding-json-schema/reference/string.html#format
        //
        // Per the JSON Schema specification, the 'format' keyword applies
        // only to values that are strings. Other types are ignored.
        if (!m_target.isString()) {
            return true;
        }

        const std::string s = m_target.asString();
        const std::string format = constraint.getFormat();
        if (format == "date") {
            // Matches dates like: 2022-07-18
            if (internal::isDate(s)) {
                return true;
            }

            if (m_results) {
                m_results->pushError(m_path, "String should be a valid date");
            }
            return false;
        } else if (format == "time") {
            // Strict mode matches times like: 16:52:45Z, 16:52:45+02:00
            // Permissive mode also matches times like 16:52:45
            if (internal::isTime(s, m_strictDateTime)) {
                return true;
            }

            if (m_results) {
                m_results->pushError(m_path, "String should be a valid time");
            }
            return false;
        } else if (format == "date-time") {
            // Strict mode matches date/times like: 2022-07-18T16:52:45Z,
            // 2022-07-18T16:52:45+02:00
            // Permissive mode also matches date/times like: 2022-07-18T16:52:45
            if (internal::isDateTime(s, m_strictDateTime)) {
                return true;
            }

            if (m_results) {
                m_results->pushError(m_path,
                                     "String should be a valid date-time");
            }
            return false;
        } else if (format == "ipv4") {
            // Matches IPv4 addresses between 0.0.0.0 and 255.255.255.255.
            if (internal::isIpv4DottedQuad(s, 0, s.size())) {
                return true;
            }

            if (m_results) {
                m_results->pushError(m_path,
                        "String should be a valid IPv4 address");
            }
            return false;
        } else if (format == "hostname") {
            // Matches host names like: www.example.com
            if (internal::isHostname(s)) {
                return true;
            }

            if (m_results) {
                m_results->pushError(m_path,
                        "String should be a valid host name");
            }
            return false;
        } else if (format == "ipv6") {
            // Matches IPv6 addresses like: 1:d6::42, ::ffff:192.168.0.1
            if (internal::isIpv6Address(s)) {
                return true;
            }

            if (m_results) {
                m_results->pushError(m_path,
                        "String should be a valid IPv6 address");
            }
            return false;
        } else if (format == "json-pointer") {
            // Matches JSON Pointers like: /foo/bar~0/baz~1
            if (internal::json_pointer::isJsonPointer(s)) {
                return true;
            }

            if (m_results) {
                m_results->pushError(m_path,
                                     "String should be a valid JSON Pointer");
            }
            return false;
        } else if (format == "relative-json-pointer") {
            // Matches Relative JSON Pointers like: 0#, 1/foo/bar
            if (internal::json_pointer::isRelativeJsonPointer(s)) {
                return true;
            }

            if (m_results) {
                m_results->pushError(
                    m_path, "String should be a valid Relative JSON Pointer");
            }
            return false;
        } else if (format == "uri-template") {
            // Matches URI Templates like: http://example.com/{term:1}/{term}
            if (internal::uri_template::isUriTemplate(s)) {
                return true;
            }

            if (m_results) {
                m_results->pushError(m_path,
                                     "String should be a valid URI Template");
            }
            return false;
        } else if (format == "regex") {
            // Matches regular expressions that the regular expression engine
            // can compile. Compilation errors can only be detected when
            // exceptions are enabled; otherwise the format is not enforced.
#if VALIJSON_USE_EXCEPTIONS
            try {
                RegexEngine regexEngine(s);
                (void)regexEngine;
            } catch (...) {
                if (m_results) {
                    m_results->pushError(
                        m_path, "String should be a valid regular expression");
                }
                return false;
            }
#endif
            return true;
        } else if (format == "uri") {
            // Matches URIs like: http://example.com/path?query#fragment
            if (internal::uri::isUri(s)) {
                return true;
            }

            if (m_results) {
                m_results->pushError(m_path, "String should be a valid URI");
            }
            return false;
        } else if (format == "uri-reference") {
            // Matches URIs and relative references like: ../path?query#fragment
            if (internal::uri::isUriReference(s)) {
                return true;
            }

            if (m_results) {
                m_results->pushError(m_path,
                                     "String should be a valid URI reference");
            }
            return false;
        } else if (format == "email") {
            // Matches e-mail addresses like: joe.bloggs@example.com
            if (internal::isEmail(s)) {
                return true;
            }

            if (m_results) {
                m_results->pushError(m_path,
                                     "String should be a valid e-mail address");
            }
            return false;
        }

        return true;
    }

    /**
     * @brief   Validate a value against a LinearItemsConstraint
     *
     * A LinearItemsConstraint represents an 'items' constraint that specifies,
     * for each item in array, an individual sub-schema that the item must
     * validate against. The LinearItemsConstraint class also captures the
     * presence of an 'additionalItems' constraint, which specifies a default
     * sub-schema that should be used if an array contains more items than
     * there are sub-schemas in the 'items' constraint.
     *
     * If the current value is not an array, validation always succeeds.
     *
     * @param  constraint  SingularItemsConstraint to validate against
     *
     * @returns  \c true if validation is successful; \c false otherwise
     */
    bool visit(const LinearItemsConstraint &constraint) override
    {
        // Ignore values that are not arrays
        if ((m_strictTypes && !m_target.isArray()) || (!m_target.maybeArray())) {
            return true;
        }

        // Sub-schema to validate against when number of items in array exceeds
        // the number of sub-schemas provided by the 'items' constraint
        const Subschema * const additionalItemsSubschema = constraint.getAdditionalItemsSubschema();

        // Track how many items are validated using 'items' constraint
        unsigned int numValidated = 0;

        // Array to validate
        const typename AdapterType::Array arr = m_target.asArray();
        const size_t arrSize = arr.size();

        // Track validation status
        bool validated = true;

        // Validate as many items as possible using 'items' sub-schemas
        const size_t itemSubschemaCount = constraint.getItemSubschemaCount();
        if (itemSubschemaCount > 0) {
            if (!additionalItemsSubschema) {
                if (arrSize > itemSubschemaCount) {
                    if (!m_results) {
                        return false;
                    }
                    m_results->pushError(m_path, "Array contains more items than allowed by items constraint.");
                    validated = false;
                }
            }

            constraint.applyToItemSubschemas(
                    ValidateItems(arr, m_path, true, m_results != nullptr,
                            m_strictTypes, m_strictDateTime, m_results, &numValidated,
                            &validated, m_regexesCache, m_strictNumbers,
                            m_depthLimit, m_depth + 1));

            if (!m_results && !validated) {
                return false;
            }
        }

        // Validate remaining items using 'additionalItems' sub-schema
        if (numValidated < arrSize) {
            if (additionalItemsSubschema) {
                // Begin validation from the first item not validated against
                // an sub-schema provided by the 'items' constraint
                unsigned int index = numValidated;
                typename AdapterType::Array::const_iterator begin = arr.begin();
                begin.advance(numValidated);
                for (typename AdapterType::Array::const_iterator itr = begin;
                        itr != arr.end(); ++itr) {

                    // Update path for current array item
                    // TODO: avoid copy
                    ValidationResults::Path newPath = m_path;
                    newPath.push_back({
                        ValidationResults::kArray,
                        std::to_string(index)
                    });

                    ValidationVisitor<AdapterType, RegexEngine> validator(
                        *itr, newPath, m_strictTypes, m_strictDateTime, m_results, m_regexesCache, m_strictNumbers,
                        m_depthLimit, m_depth + 1);

                    if (!validator.validateSchema(*additionalItemsSubschema)) {
                        if (m_results) {
                            m_results->pushError(m_path, "Failed to validate item #" + std::to_string(index) +
                                    " against additional items schema.");
                            validated = false;
                        } else {
                            return false;
                        }
                    }

                    index++;
                }

            } else if (m_results) {
                m_results->pushError(m_path, "Cannot validate item #" + std::to_string(numValidated) +
                        " or greater using 'items' constraint or 'additionalItems' constraint.");
                validated = false;

            } else {
                return false;
            }
        }

        return validated;
    }

    /**
     * @brief   Validate a value against a MaximumConstraint object
     *
     * @param   constraint  Constraint that the target must validate against
     *
     * @return  \c true if constraints are satisfied; \c false otherwise
     */
    bool visit(const MaximumConstraint &constraint) override
    {
        if ((m_strictTypes && !m_target.isNumber()) || !m_target.maybeDouble()) {
            // Ignore values that are not numbers
            return true;
        }

        double value = 0.;
        if (!m_target.asDouble(value)) {
            if (m_results) {
                m_results->pushError(m_path, "Value could not be converted to a number to check the maximum constraint");
            }
            return false;
        }

        if (m_strictNumbers && !std::isfinite(value)) {
            return true;
        }

        const double maximum = constraint.getMaximum();
        const bool exclusive = constraint.getExclusiveMaximum();
        const bool violatesBound = std::isnan(value) ||
                (exclusive ? value >= maximum : value > maximum);
        if (!violatesBound) {
            return true;
        }

        if (m_results) {
            const char *message = exclusive ? "Expected number less than "
                                            : "Expected number less than or equal to ";
            m_results->pushError(m_path, message + std::to_string(maximum));
        }
        return false;
    }

    /**
     * @brief   Validate a value against a MaxItemsConstraint
     *
     * @param   constraint  Constraint that the target must validate against
     *
     * @return  \c true if constraint is satisfied; \c false otherwise
     */
    bool visit(const MaxItemsConstraint &constraint) override
    {
        if ((m_strictTypes && !m_target.isArray()) || !m_target.maybeArray()) {
            return true;
        }

        const uint64_t maxItems = constraint.getMaxItems();
        if (m_target.asArray().size() <= maxItems) {
            return true;
        }

        if (m_results) {
            m_results->pushError(m_path, "Array should contain no more than " + std::to_string(maxItems) +
                    " elements.");
        }

        return false;
    }

    /**
     * @brief   Validate a value against a MaxLengthConstraint
     *
     * @param   constraint  Constraint that the target must validate against
     *
     * @return  \c true if constraint is satisfied; \c false otherwise
     */
    bool visit(const MaxLengthConstraint &constraint) override
    {
        if ((m_strictTypes && !m_target.isString()) || !m_target.maybeString()) {
            return true;
        }

        const std::string s = m_target.asString();
        const uint64_t len = utils::u8_strlen(s.c_str(), s.size());
        const uint64_t maxLength = constraint.getMaxLength();
        if (len <= maxLength) {
            return true;
        }

        if (m_results) {
            m_results->pushError(m_path, "String should be no more than " + std::to_string(maxLength) +
                    " characters in length.");
        }

        return false;
    }

    /**
     * @brief   Validate a value against a MaxPropertiesConstraint
     *
     * @param   constraint  Constraint that the target must validate against
     *
     * @return  \c true if the constraint is satisfied; \c false otherwise
     */
    bool visit(const MaxPropertiesConstraint &constraint) override
    {
        if ((m_strictTypes && !m_target.isObject()) || !m_target.maybeObject()) {
            return true;
        }

        const uint64_t maxProperties = constraint.getMaxProperties();

        if (m_target.asObject().size() <= maxProperties) {
            return true;
        }

        if (m_results) {
            m_results->pushError(m_path, "Object should have no more than " + std::to_string(maxProperties) +
                    " properties.");
        }

        return false;
    }

    /**
     * @brief   Validate a value against a MinimumConstraint
     *
     * @param   constraint  Constraint that the target must validate against
     *
     * @return  \c true if the constraint is satisfied; \c false otherwise
     */
    bool visit(const MinimumConstraint &constraint) override
    {
        if ((m_strictTypes && !m_target.isNumber()) || !m_target.maybeDouble()) {
            // Ignore values that are not numbers
            return true;
        }

        double value = 0.;
        if (!m_target.asDouble(value)) {
            if (m_results) {
                m_results->pushError(m_path, "Value could not be converted to a number to check the minimum constraint");
            }
            return false;
        }

        if (m_strictNumbers && !std::isfinite(value)) {
            return true;
        }

        const double minimum = constraint.getMinimum();
        const bool exclusive = constraint.getExclusiveMinimum();
        const bool violatesBound = std::isnan(value) ||
                (exclusive ? value <= minimum : value < minimum);
        if (!violatesBound) {
            return true;
        }

        if (m_results) {
            const char *message = exclusive ? "Expected number greater than "
                                            : "Expected number greater than or equal to ";
            m_results->pushError(m_path, message + std::to_string(minimum));
        }
        return false;
    }

    /**
     * @brief   Validate a value against a MinItemsConstraint
     *
     * @param   constraint  Constraint that the target must validate against
     *
     * @return  \c true if the constraint is satisfied; \c false otherwise
     */
    bool visit(const MinItemsConstraint &constraint) override
    {
        if ((m_strictTypes && !m_target.isArray()) || !m_target.maybeArray()) {
            return true;
        }

        const uint64_t minItems = constraint.getMinItems();
        if (m_target.asArray().size() >= minItems) {
            return true;
        }

        if (m_results) {
            m_results->pushError(m_path, "Array should contain no fewer than " + std::to_string(minItems) +
                    " elements.");
        }

        return false;
    }

    /**
     * @brief   Validate a value against a MinLengthConstraint
     *
     * @param   constraint  Constraint that the target must validate against
     *
     * @return  \c true if the constraint is satisfied; \c false otherwise
     */
    bool visit(const MinLengthConstraint &constraint) override
    {
        if ((m_strictTypes && !m_target.isString()) || !m_target.maybeString()) {
            return true;
        }

        const std::string s = m_target.asString();
        const uint64_t len = utils::u8_strlen(s.c_str(), s.size());
        const uint64_t minLength = constraint.getMinLength();
        if (len >= minLength) {
            return true;
        }

        if (m_results) {
            m_results->pushError(m_path, "String should be no fewer than " + std::to_string(minLength) +
                    " characters in length.");
        }

        return false;
    }

    /**
     * @brief   Validate a value against a MinPropertiesConstraint
     *
     * @param   constraint  Constraint that the target must validate against
     *
     * @return  \c true if the constraint is satisfied; \c false otherwise
     */
    bool visit(const MinPropertiesConstraint &constraint) override
    {
        if ((m_strictTypes && !m_target.isObject()) || !m_target.maybeObject()) {
            return true;
        }

        const uint64_t minProperties = constraint.getMinProperties();

        if (m_target.asObject().size() >= minProperties) {
            return true;
        }

        if (m_results) {
            m_results->pushError(m_path, "Object should have no fewer than " + std::to_string(minProperties) +
                    " properties.");
        }

        return false;
    }

    /**
     * @brief   Validate a value against a MultipleOfDoubleConstraint
     *
     * @param   constraint  Constraint that the target must validate against
     *
     * @return  \c true if the constraint is satisfied; \c false otherwise
     */
    bool visit(const MultipleOfDoubleConstraint &constraint) override
    {
        const double divisor = constraint.getDivisor();

        double d = 0.;
        if (m_target.maybeDouble()) {
            if (!m_target.asDouble(d)) {
                if (m_results) {
                    m_results->pushError(m_path, "Value could not be converted "
                            "to a number to check if it is a multiple of " + std::to_string(divisor));
                }
                return false;
            }
        } else if (m_target.maybeInteger()) {
            int64_t i = 0;
            if (!m_target.asInteger(i)) {
                if (m_results) {
                    m_results->pushError(m_path, "Value could not be converted "
                            "to a number to check if it is a multiple of " + std::to_string(divisor));
                }
                return false;
            }
            d = static_cast<double>(i);
        } else {
            return true;
        }

        if (d == 0) {
            return true;
        }

        if (divisor == 0) {
            return false;
        }

        // Determine whether 'd' is an exact multiple of 'divisor' using
        // d / divisor, with a relative tolerance to absorb floating-point
        // error. This handles edge cases such as a large integer being a
        // multiple of a very small fraction (e.g. 12391239123 and 1e-8).
        const double quotient = d / divisor;
        if (!std::isfinite(quotient)) {
            // The quotient overflows, for example 1e308 divided by 0.5. The
            // remainder is computed exactly, so check that it is zero instead:
            // 1e308 is a multiple of 0.5, but not of 0.123456789.
            if (std::fmod(d, divisor) != 0) {
                if (m_results) {
                    m_results->pushError(m_path, "Value should be a multiple of " + std::to_string(divisor));
                }
                return false;
            }

            return true;
        }

        const double rounded = std::round(quotient);
        const double diff = std::fabs(quotient - rounded);
        const double tolerance = std::max(std::fabs(quotient), 1.0)
                * std::numeric_limits<double>::epsilon();

        if (diff > tolerance) {
            if (m_results) {
                m_results->pushError(m_path, "Value should be a multiple of " + std::to_string(divisor));
            }
            return false;
        }

        return true;
    }

    /**
     * @brief   Validate a value against a MultipleOfIntConstraint
     *
     * @param   constraint  Constraint that the target must validate against
     *
     * @return  \c true if the constraint is satisfied; \c false otherwise
     */
    bool visit(const MultipleOfIntConstraint &constraint) override
    {
        const int64_t divisor = constraint.getDivisor();

        bool isMultiple;
        if (m_target.maybeInteger()) {
            int64_t i = 0;
            if (!m_target.asInteger(i)) {
                if (m_results) {
                    m_results->pushError(m_path, "Value could not be converted to an integer for multipleOf check");
                }
                return false;
            }
            isMultiple = divisor > 0 && i % divisor == 0;
        } else if (m_target.maybeDouble()) {
            double d;
            if (!m_target.asDouble(d)) {
                if (m_results) {
                    m_results->pushError(m_path, "Value could not be converted to a double for multipleOf check");
                }
                return false;
            }
            isMultiple = detail::isMultipleOfInteger(d, divisor);
        } else {
            return true;
        }

        if (!isMultiple && m_results) {
            m_results->pushError(m_path, "Value should be a multiple of " + std::to_string(divisor));
        }

        return isMultiple;
    }

    /**
     * @brief   Validate a value against a NotConstraint
     *
     * If the subschema NotConstraint currently holds a nullptr, the
     * schema will be treated like the empty schema. Therefore validation
     * will always fail.
     *
     * @param   constraint  Constraint that the target must validate against
     *
     * @return  \c true if the constraint is satisfied; \c false otherwise
     */
    bool visit(const NotConstraint &constraint) override
    {
        const Subschema *subschema = constraint.getSubschema();
        if (!subschema) {
            // Treat nullptr like empty schema
            return false;
        }

        ValidationVisitor<AdapterType, RegexEngine> v(m_target, m_path, m_strictTypes, m_strictDateTime, nullptr, m_regexesCache, m_strictNumbers,
            m_depthLimit, m_depth);
        if (v.validateSchema(*subschema)) {
            if (m_results) {
                m_results->pushError(m_path,
                        "Target should not validate against schema specified in 'not' constraint.");
            }

            return false;
        }

        return true;
    }

    /**
     * @brief   Validate a value against a OneOfConstraint
     *
     * @param   constraint  Constraint that the target must validate against
     *
     * @return  \c true if the constraint is satisfied; \c false otherwise
     */
    bool visit(const OneOfConstraint &constraint) override
    {
        unsigned int numValidated = 0;

        ValidationResults newResults;
        ValidationResults *childResults = (m_results) ? &newResults : nullptr;
        ValidationVisitor<AdapterType, RegexEngine> v(
            m_target, m_path, m_strictTypes, m_strictDateTime, childResults, m_regexesCache, m_strictNumbers,
            m_depthLimit, m_depth);

        constraint.applyToSubschemas(
                ValidateSubschemas(m_target, m_path, true, true, v, childResults, &numValidated, nullptr));

        if (numValidated == 0) {
            if (m_results) {
                ValidationResults::Error childError;
                while (childResults->popError(childError)) {
                    m_results->pushError(childError);
                }
                m_results->pushError(m_path, "Failed to validate against any "
                        "child schemas allowed by oneOf constraint.");
            }
            return false;
        } else if (numValidated != 1) {
            if (m_results) {
                m_results->pushError(m_path, "Failed to validate against exactly one child schema.");
            }
            return false;
        }

        return true;
    }

    /**
     * @brief   Validate a value against a PatternConstraint
     *
     * @param   constraint  Constraint that the target must validate against
     *
     * @return  \c true if the constraint is satisfied; \c false otherwise
     */
    bool visit(const PatternConstraint &constraint) override
    {
        if ((m_strictTypes && !m_target.isString()) || !m_target.maybeString()) {
            return true;
        }

        std::string pattern(constraint.getPattern<std::string::allocator_type>());
        auto it = m_regexesCache.find(pattern);
        if (it == m_regexesCache.end()) {
            it = m_regexesCache.emplace(pattern, RegexEngine(pattern)).first;
        }

        if (!RegexEngine::search(m_target.asString(), it->second)) {
            if (m_results) {
                m_results->pushError(m_path, "Failed to match regex specified by 'pattern' constraint.");
            }

            return false;
        }

        return true;
    }

    /**
     * @brief   Validate a value against a PatternConstraint
     *
     * @param   constraint  Constraint that the target must validate against
     *
     * @return  \c true if the constraint is satisfied; \c false otherwise
     */
    bool visit(const constraints::PolyConstraint &constraint) override
    {
        return constraint.validate(m_target, m_path, m_results);
    }

    /**
     * @brief   Validate a value against a PropertiesConstraint
     *
     * Validation of an object against a PropertiesConstraint proceeds in three
     * stages. The first stage finds all properties in the object that have a
     * corresponding subschema in the constraint, and validates those properties
     * recursively.
     *
     * Next, the object's properties will be validated against the subschemas
     * for any 'patternProperties' that match a given property name. A property
     * is required to validate against the sub-schema for all patterns that it
     * matches.
     *
     * Finally, any properties that have not yet been validated against at least
     * one subschema will be validated against the 'additionalItems' subschema.
     * If this subschema is not present, then all properties must have been
     * validated at least once.
     *
     * Non-object values are always considered valid.
     *
     * @param   constraint  Constraint that the target must validate against
     *
     * @return  \c true if the constraint is satisfied; \c false otherwise
     */
    bool visit(const PropertiesConstraint &constraint) override
    {
        if ((m_strictTypes && !m_target.isObject()) || !m_target.maybeObject()) {
            return true;
        }

        bool validated = true;

        // Track which properties have already been validated
        std::set<std::string> propertiesMatched;

        // Validate properties against subschemas for matching 'properties'
        // constraints
        const typename AdapterType::Object object = m_target.asObject();
        constraint.applyToProperties(
                ValidatePropertySubschemas(
                        object, m_path, true, m_results != nullptr, true, m_strictTypes,
                        m_strictDateTime, m_results,
                        &propertiesMatched, &validated, m_regexesCache, m_strictNumbers,
                        m_depthLimit, m_depth + 1));

        // Exit early if validation failed, and we're not collecting exhaustive
        // validation results
        if (!validated && !m_results) {
            return false;
        }

        // Validate properties against subschemas for matching patternProperties
        // constraints
        constraint.applyToPatternProperties(
                ValidatePatternPropertySubschemas(
                        object, m_path, true, false, true, m_strictTypes, m_strictDateTime,
                        m_results, &propertiesMatched,
                        &validated, m_regexesCache, m_strictNumbers,
                        m_depthLimit, m_depth + 1));

        // Validate against additionalProperties subschema for any properties
        // that have not yet been matched
        const Subschema *additionalPropertiesSubschema =
                constraint.getAdditionalPropertiesSubschema();
        if (!additionalPropertiesSubschema) {
            if (propertiesMatched.size() != m_target.getObjectSize()) {
                if (m_results) {
                    std::string unwanted;
                    for (const typename AdapterType::ObjectMember m : object) {
                        if (propertiesMatched.find(m.first) == propertiesMatched.end()) {
                            unwanted = m.first;
                            break;
                        }
                    }
                    m_results->pushError(m_path, "Object contains a property "
                            "that could not be validated using 'properties' "
                            "or 'additionalProperties' constraints: '" + unwanted + "'.");
                }

                return false;
            }

            return validated;
        }

        for (const typename AdapterType::ObjectMember m : object) {
            if (propertiesMatched.find(m.first) == propertiesMatched.end()) {
                // Update path
                ValidationResults::Path newPath = m_path;
                newPath.push_back({
                    ValidationResults::kObject,
                    m.first
                });

                // Create a validator to validate the property's value
                ValidationVisitor validator(m.second, newPath, m_strictTypes, m_strictDateTime, m_results, m_regexesCache, m_strictNumbers,
                    m_depthLimit, m_depth + 1);
                if (!validator.validateSchema(*additionalPropertiesSubschema)) {
                    if (m_results) {
                        m_results->pushError(m_path, "Failed to validate against additional properties schema.");
                    }

                    validated = false;
                }
            }
        }

        return validated;
    }

    /**
     * @brief   Validate a value against a PropertyNamesConstraint
     *
     * @param   constraint  Constraint that the target must validate against
     *
     * @return  \c true if validation succeeds; \c false otherwise
     */
    bool visit(const PropertyNamesConstraint &constraint) override
    {
        if ((m_strictTypes && !m_target.isObject()) || !m_target.maybeObject()) {
            return true;
        }

        bool validated = true;
        for (const typename AdapterType::ObjectMember m : m_target.asObject()) {
            adapters::StdStringAdapter stringAdapter(m.first);
            ValidationVisitor<adapters::StdStringAdapter, RegexEngine> validator(
                stringAdapter, m_path, m_strictTypes, m_strictDateTime, nullptr, m_regexesCache, m_strictNumbers,
                m_depthLimit, m_depth);

            if (!validator.validateSchema(*constraint.getSubschema())) {
                if (!m_results) {
                    return false;
                }
                m_results->pushError(m_path, "Failed to validate property name '" + m.first +
                        "' against 'propertyNames' subschema.");
                validated = false;
            }
        }

        return validated;
    }

    /**
     * @brief   Validate a value against a RequiredConstraint
     *
     * A required constraint specifies a list of properties that must be present
     * in the target.
     *
     * @param   constraint  Constraint that the target must validate against
     *
     * @return  \c true if validation succeeds; \c false otherwise
     */
    bool visit(const RequiredConstraint &constraint) override
    {
        if ((m_strictTypes && !m_target.isObject()) || !m_target.maybeObject()) {
            return true;
        }

        bool validated = true;
        const typename AdapterType::Object object = m_target.asObject();
        constraint.applyToRequiredProperties(
                ValidateProperties(object, m_path, true, m_results != nullptr, m_results, &validated));

        return validated;
    }

    /**
     * @brief  Validate a value against a SingularItemsConstraint
     *
     * A SingularItemsConstraint represents an 'items' constraint that specifies
     * a sub-schema against which all items in an array must validate. If the
     * current value is not an array, validation always succeeds.
     *
     * @param  constraint  SingularItemsConstraint to validate against
     *
     * @returns  \c true if validation is successful; \c false otherwise
     */
    bool visit(const SingularItemsConstraint &constraint) override
    {
        // Ignore values that are not arrays
        if (!m_target.isArray()) {
            return true;
        }

        // Schema against which all items must validate
        const Subschema *itemsSubschema = constraint.getItemsSubschema();

        // Default items sub-schema accepts all values
        if (!itemsSubschema) {
            return true;
        }

        // Track whether validation has failed
        bool validated = true;

        unsigned int index = 0;
        for (const AdapterType &item : m_target.getArray()) {
            // Update path for current array item
            ValidationResults::Path newPath = m_path;
            newPath.push_back({
                ValidationResults::kArray,
                std::to_string(index)
            });

            // Create a validator for the current array item
            ValidationVisitor<AdapterType, RegexEngine> validationVisitor(
                item, newPath, m_strictTypes, m_strictDateTime, m_results, m_regexesCache, m_strictNumbers,
                m_depthLimit, m_depth + 1);

            // Perform validation
            if (!validationVisitor.validateSchema(*itemsSubschema)) {
                if (m_results) {
                    m_results->pushError(m_path, "Failed to validate item #" + std::to_string(index) + " in array.");
                    validated = false;
                } else {
                    return false;
                }
            }

            index++;
        }

        return validated;
    }

    /**
     * @brief   Validate a value against a TypeConstraint
     *
     * Checks that the target is one of the valid named types, or matches one
     * of a set of valid sub-schemas.
     *
     * @param   constraint  TypeConstraint to validate against
     *
     * @return  \c true if validation is successful; \c false otherwise
     */
    bool visit(const TypeConstraint &constraint) override
    {
        // Check named types
        {
            // ValidateNamedTypes functor assumes target is invalid
            bool validated = false;
            constraint.applyToNamedTypes(ValidateNamedTypes(m_target, false, true, m_strictTypes, m_strictNumbers,
                    constraint.getIntegralNumbersAreIntegers(), &validated));
            if (validated) {
                return true;
            }
        }

        // Check schema-based types
        {
            unsigned int numValidated = 0;
            constraint.applyToSchemaTypes(
                    ValidateSubschemas(m_target, m_path, false, true, *this, nullptr, &numValidated, nullptr));
            if (numValidated > 0) {
                return true;
            } else if (m_results) {
                m_results->pushError(m_path, "Value type not permitted by 'type' constraint.");
            }
        }

        return false;
    }

    /**
     * @brief   Validate the uniqueItems constraint represented by a
     *          UniqueItems object.
     *
     * A uniqueItems constraint requires that each of the values in an array
     * are unique. Comparison is performed recursively.
     *
     * @param   constraint  Constraint that the target must validate against
     *
     * @return  true if validation succeeds, false otherwise
     */
    bool visit(const UniqueItemsConstraint &) override
    {
        if ((m_strictTypes && !m_target.isArray()) || !m_target.maybeArray()) {
            return true;
        }

        size_t array_size = m_target.getArraySize();

        // Arrays with fewer than two elements cannot contain duplicates,
        // and must not be inspected any further: fingerprinting a single
        // element could fail (or throw, for adapters whose object keys
        // are not plain strings) where the pairwise scan compared nothing.
        if (array_size < 2) {
            return true;
        }

        // Comparing every pair of elements is quadratic in the size of the
        // array, which makes validating a large array of distinct values
        // (for example 20,000 short strings, under 2 MB of JSON) take tens
        // of seconds. Instead, compute a digest ("fingerprint") of each
        // element once, sort the digests, and only run the exact equalTo()
        // comparison for elements whose digests match. Equal elements
        // always produce the same digest, so no duplicate can be missed;
        // distinct elements that happen to collide are separated by the
        // exact comparison.
        //
        // The digest mirrors the strict equalTo() semantics of
        // BasicAdapter: null, bool, number (compared as double, so 1 and
        // 1.0 are equal and -0.0 equals 0.0), string, array (ordered) and
        // object (member order ignored). Elements that cannot be digested
        // unambiguously -- values matching more than one type category
        // (weakly typed adapters), duplicate object keys, non-scalar
        // object keys (which some adapters cannot present as strings),
        // nesting beyond a depth limit, or values the adapter cannot
        // read back -- fall back to pairwise comparison against every
        // other element, so behaviour for those elements is unchanged.
        // NaN is never equal to anything, including itself, so elements
        // containing NaN are given a digest that is unique per occurrence.
        //
        // Digesting is linear in the size of an element as stored by most
        // adapters, however large it is, so no size limit is needed for
        // them. Adapters where reading a value can expand shared
        // structure or is otherwise expensive (YAML aliases, where a
        // scalar is re-parsed on every read) report that expanded cost
        // through checkFingerprintBudget() before anything is read, and
        // elements are only digested within a per-element budget and a
        // budget for the array as a whole. Elements over either budget
        // keep the pairwise behaviour, so the extra work is bounded
        // regardless of how a document shares its values.
        struct Fingerprint
        {
            struct Digest
            {
                uint64_t first;
                uint64_t second;

                bool operator==(const Digest &other) const
                {
                    return first == other.first && second == other.second;
                }

                bool operator<(const Digest &other) const
                {
                    return first != other.first ? first < other.first
                                                 : second < other.second;
                }
            };

            struct Hasher
            {
                uint64_t first = UINT64_C(14695981039346656037);
                uint64_t second = UINT64_C(14695981039346656037);

                void update(const void *data, size_t size)
                {
                    const unsigned char *bytes =
                        static_cast<const unsigned char *>(data);
                    for (size_t i = 0; i < size; ++i) {
                        first ^= bytes[i];
                        first *= UINT64_C(1099511628211);
                        second ^= bytes[i];
                        second *= UINT64_C(14029467366897019727);
                    }
                }

                void update(char byte)
                {
                    update(&byte, 1);
                }

                void updateU64(uint64_t value)
                {
                    unsigned char bytes[8];
                    for (int i = 0; i < 8; ++i) {
                        bytes[i] = static_cast<unsigned char>(value & 0xff);
                        value >>= 8;
                    }
                    update(bytes, sizeof(bytes));
                }

                void updateDigest(const Digest &digest)
                {
                    updateU64(digest.first);
                    updateU64(digest.second);
                }

                Digest digest() const
                {
                    Digest result = { first, second };
                    return result;
                }
            };

            static bool compute(const AdapterType &value, unsigned int depth,
                    Digest &result, bool &containsNaN)
            {
                if (depth > 128) {
                    return false;
                }

                // Strict adapters present each value as exactly one type,
                // so the first match decides; weakly typed adapters can
                // present a value as several types, and such values are
                // left to pairwise comparison.
                enum Category { kNone, kNull, kBool, kNumber, kString,
                                kArray, kObject };
                Category category = kNone;
                if (value.hasStrictTypes()) {
                    if (value.isNull()) {
                        category = kNull;
                    } else if (value.isBool()) {
                        category = kBool;
                    } else if (value.isNumber()) {
                        category = kNumber;
                    } else if (value.isString()) {
                        category = kString;
                    } else if (value.isArray()) {
                        category = kArray;
                    } else if (value.isObject()) {
                        category = kObject;
                    }
                } else {
                    const int categories = (value.isNull() ? 1 : 0)
                        + (value.isBool() ? 1 : 0)
                        + (value.isNumber() ? 1 : 0)
                        + (value.isString() ? 1 : 0)
                        + (value.isArray() ? 1 : 0)
                        + (value.isObject() ? 1 : 0);
                    if (categories != 1) {
                        return false;
                    }
                    category = value.isNull() ? kNull
                        : value.isBool() ? kBool
                        : value.isNumber() ? kNumber
                        : value.isString() ? kString
                        : value.isArray() ? kArray : kObject;
                }

                Hasher hasher;

                switch (category) {
                case kNone:
                    return false;

                case kNull:
                    hasher.update('n');
                    break;

                case kBool: {
                    bool boolean = false;
                    if (!value.asBool(boolean)) {
                        return false;
                    }
                    hasher.update('b');
                    hasher.update(boolean ? '\x01' : '\x00');
                    break;
                }

                case kNumber: {
                    double number = 0.0;
                    if (!value.getNumber(number)) {
                        return false;
                    }
                    if (std::isnan(number)) {
                        containsNaN = true;
                    } else if (number == 0.0) {
                        number = 0.0; // normalise -0.0
                    }
                    uint64_t bits = 0;
                    std::memcpy(&bits, &number, sizeof(bits));
                    hasher.update('d');
                    hasher.updateU64(bits);
                    break;
                }

                case kString: {
                    std::string string;
                    if (!value.asString(string)) {
                        return false;
                    }
                    hasher.update('s');
                    hasher.updateU64(static_cast<uint64_t>(string.size()));
                    hasher.update(string.data(), string.size());
                    break;
                }

                case kArray: {
                    size_t size = 0;
                    if (!value.getArraySize(size)) {
                        return false;
                    }
                    hasher.update('a');
                    hasher.updateU64(static_cast<uint64_t>(size));
                    size_t count = 0;
                    for (const AdapterType element : value.asArray()) {
                        Digest child;
                        if (!compute(element, depth + 1, child, containsNaN)) {
                            return false;
                        }
                        hasher.updateDigest(child);
                        ++count;
                    }
                    if (count != size) {
                        return false;
                    }
                    break;
                }

                case kObject: {
                    // Member order must not affect the digest, and
                    // duplicate keys make equalTo() semantics
                    // order-dependent, so those objects are left to
                    // pairwise comparison.
                    size_t size = 0;
                    if (!value.getObjectSize(size)) {
                        return false;
                    }
                    std::vector<std::pair<std::string, AdapterType>> members;
                    members.reserve(size);
#if VALIJSON_USE_EXCEPTIONS
                    try {
#endif
                        for (const typename AdapterType::ObjectMember member : value.asObject()) {
                            // Some adapters (for example YAML) cannot
                            // present non-scalar keys as strings and throw
                            // here; such objects keep the pairwise
                            // behaviour instead. Adapters that can detect
                            // this in advance reject the value in
                            // checkFingerprintBudget(), which also covers
                            // builds with VALIJSON_USE_EXCEPTIONS=0.
                            members.emplace_back(member.first, member.second);
                        }
#if VALIJSON_USE_EXCEPTIONS
                    } catch (...) {
                        return false;
                    }
#endif
                    if (members.size() != size) {
                        return false;
                    }
                    // Sort member indexes rather than the members
                    // themselves, as adapter types are not necessarily
                    // assignable.
                    std::vector<size_t> order(members.size());
                    for (size_t i = 0; i < order.size(); ++i) {
                        order[i] = i;
                    }
                    std::sort(order.begin(), order.end(),
                            [&members](size_t lhs, size_t rhs) {
                                return members[lhs].first < members[rhs].first;
                            });
                    hasher.update('o');
                    hasher.updateU64(static_cast<uint64_t>(size));
                    for (size_t i = 0; i < order.size(); ++i) {
                        const std::pair<std::string, AdapterType> &member =
                            members[order[i]];
                        if (i > 0 && member.first == members[order[i - 1]].first) {
                            return false;
                        }
                        hasher.updateU64(
                                static_cast<uint64_t>(member.first.size()));
                        hasher.update(member.first.data(), member.first.size());
                        Digest child;
                        if (!compute(member.second, depth + 1, child,
                                containsNaN)) {
                            return false;
                        }
                        hasher.updateDigest(child);
                    }
                    break;
                }
                }

                result = hasher.digest();
                return true;
            }
        };

        std::vector<AdapterType> elements;
        elements.reserve(array_size);
        for (const AdapterType element : m_target.asArray()) {
            elements.push_back(element);
        }
        array_size = elements.size();

        struct Item
        {
            typename Fingerprint::Digest digest;
            size_t index;
            bool fingerprintable;
        };
        std::vector<Item> items;
        items.reserve(array_size);

        // Budgets for adapters that report an expanded cost: a limit for
        // each element, and a limit for the array as a whole that grows
        // with the number of elements, so that large arrays of small
        // elements are still digested in full.
        const size_t perElementBudget = 1024 * 1024;
        const size_t totalBudget = std::max<size_t>(16 * 1024 * 1024,
                array_size > SIZE_MAX / 8192 ? SIZE_MAX : array_size * 8192);
        size_t usedBudget = 0;

        for (size_t i = 0; i < array_size; ++i) {
            Item item;
            item.index = i;
            const size_t remainingBudget = totalBudget > usedBudget
                ? totalBudget - usedBudget : 0;
            size_t used = 0;
            item.fingerprintable = elements[i].checkFingerprintBudget(
                    std::min(perElementBudget, remainingBudget), used);
            usedBudget += used;
            if (item.fingerprintable) {
                bool containsNaN = false;
                item.fingerprintable = Fingerprint::compute(
                        elements[i], 0, item.digest, containsNaN);
                if (!item.fingerprintable && m_depthLimit
                        && (m_depth >= m_depthLimit->maxDepth
                            || detail::isNestedDeeperThan(elements[i],
                                    m_depthLimit->maxDepth - m_depth - 1))) {
                    // Nesting is one of the reasons for an element not to
                    // be digested. Comparing elements is recursive, and
                    // not subject to the limit in validateSchema().
                    m_depthLimit->exceed(m_path);
                    return false;
                }
                if (item.fingerprintable && containsNaN) {
                    // NaN never compares equal, so make this digest
                    // unique to this occurrence.
                    item.digest.first ^= UINT64_C(0x9e3779b97f4a7c15) + i;
                    item.digest.second ^= (i + 1) * UINT64_C(0xbf58476d1ce4e5b9);
                }
            }
            items.push_back(item);
        }

        std::vector<std::pair<size_t, size_t>> duplicates;

        // Elements with identical digests are the only fingerprintable
        // pairs that can be equal; verify each such pair exactly.
        std::vector<const Item *> fingerprintable;
        fingerprintable.reserve(items.size());
        for (const Item &item : items) {
            if (item.fingerprintable) {
                fingerprintable.push_back(&item);
            }
        }
        std::sort(fingerprintable.begin(), fingerprintable.end(),
                [](const Item *lhs, const Item *rhs) {
                    if (!(lhs->digest == rhs->digest)) {
                        return lhs->digest < rhs->digest;
                    }
                    return lhs->index < rhs->index;
                });
        for (size_t groupBegin = 0; groupBegin < fingerprintable.size(); ) {
            size_t groupEnd = groupBegin + 1;
            while (groupEnd < fingerprintable.size()
                    && fingerprintable[groupEnd]->digest
                        == fingerprintable[groupBegin]->digest) {
                ++groupEnd;
            }
            for (size_t i = groupBegin; i < groupEnd; ++i) {
                for (size_t j = i + 1; j < groupEnd; ++j) {
                    const size_t outerIndex = fingerprintable[i]->index;
                    const size_t innerIndex = fingerprintable[j]->index;
                    if (elements[outerIndex].equalTo(elements[innerIndex], true)) {
                        if (!m_results) {
                            return false;
                        }
                        duplicates.emplace_back(outerIndex, innerIndex);
                    }
                }
            }
            groupBegin = groupEnd;
        }

        // Elements that could not be fingerprinted keep the original
        // pairwise behaviour against every other element.
        for (const Item &item : items) {
            if (item.fingerprintable) {
                continue;
            }
            for (size_t other = 0; other < array_size; ++other) {
                if (other == item.index) {
                    continue;
                }
                if (other < item.index && !items[other].fingerprintable) {
                    continue; // already compared from the other side
                }
                const size_t outerIndex = std::min(item.index, other);
                const size_t innerIndex = std::max(item.index, other);
                if (elements[outerIndex].equalTo(elements[innerIndex], true)) {
                    if (!m_results) {
                        return false;
                    }
                    duplicates.emplace_back(outerIndex, innerIndex);
                }
            }
        }

        if (duplicates.empty()) {
            return true;
        }

        // Report violations in the same order as the pairwise scan did.
        std::sort(duplicates.begin(), duplicates.end());
        for (const std::pair<size_t, size_t> &duplicate : duplicates) {
            m_results->pushError(m_path, "Elements at indexes #"
                + std::to_string(duplicate.first)
                + " and #" + std::to_string(duplicate.second)
                + " violate uniqueness constraint.");
        }
        return false;
    }

private:

    /**
     * @brief  Functor to compare a node with a collection of values
     */
    struct ValidateEquality
    {
        ValidateEquality(
                const AdapterType &target,
                const ValidationResults::Path &path,
                bool continueOnSuccess,
                bool continueOnFailure,
                bool strictTypes,
                ValidationResults *results,
                unsigned int *numValidated)
          : m_target(target),
            m_path(path),
            m_continueOnSuccess(continueOnSuccess),
            m_continueOnFailure(continueOnFailure),
            m_strictTypes(strictTypes),
            m_results(results),
            m_numValidated(numValidated) { }

        template<typename OtherValue>
        bool operator()(const OtherValue &value) const
        {
            if (value.equalTo(m_target, m_strictTypes)) {
                if (m_numValidated) {
                    (*m_numValidated)++;
                }

                return m_continueOnSuccess;
            }

            if (m_results) {
                m_results->pushError(m_path, "Target value and comparison value are not equal");
            }

            return m_continueOnFailure;
        }

    private:
        const AdapterType &m_target;
        const ValidationResults::Path &m_path;
        bool m_continueOnSuccess;
        bool m_continueOnFailure;
        bool m_strictTypes;
        ValidationResults * const m_results;
        unsigned int * const m_numValidated;
    };

    /**
     * @brief  Functor to validate the presence of a set of properties
     */
    struct ValidateProperties
    {
        ValidateProperties(
                const typename AdapterType::Object &object,
                const ValidationResults::Path &path,
                bool continueOnSuccess,
                bool continueOnFailure,
                ValidationResults *results,
                bool *validated)
          : m_object(object),
            m_path(path),
            m_continueOnSuccess(continueOnSuccess),
            m_continueOnFailure(continueOnFailure),
            m_results(results),
            m_validated(validated) { }

        template<typename StringType>
        bool operator()(const StringType &property) const
        {
            if (m_object.find(property.c_str()) == m_object.end()) {
                if (m_validated) {
                    *m_validated = false;
                }

                if (m_results) {
                    m_results->pushError(m_path, "Missing required property '" +
                            std::string(property.c_str()) + "'.");
                }

                return m_continueOnFailure;
            }

            return m_continueOnSuccess;
        }

    private:
        const typename AdapterType::Object &m_object;
        const ValidationResults::Path &m_path;
        bool m_continueOnSuccess;
        bool m_continueOnFailure;
        ValidationResults * const m_results;
        bool * const m_validated;
    };

    /**
     * @brief  Functor to validate property-based dependencies
     */
    struct ValidatePropertyDependencies
    {
        ValidatePropertyDependencies(
                const typename AdapterType::Object &object,
                const ValidationResults::Path &path,
                ValidationResults *results,
                bool *validated)
          : m_object(object),
            m_path(path),
            m_results(results),
            m_validated(validated) { }

        template<typename StringType, typename ContainerType>
        bool operator()(const StringType &propertyName, const ContainerType &dependencyNames) const
        {
            const std::string propertyNameKey(propertyName.c_str());
            if (m_object.find(propertyNameKey) == m_object.end()) {
                return true;
            }

            typedef typename ContainerType::value_type ValueType;
            for (const ValueType &dependencyName : dependencyNames) {
                const std::string dependencyNameKey(dependencyName.c_str());
                if (m_object.find(dependencyNameKey) == m_object.end()) {
                    if (m_validated) {
                        *m_validated = false;
                    }
                    if (m_results) {
                        m_results->pushError(m_path, "Missing dependency '" + dependencyNameKey + "'.");
                    } else {
                        return false;
                    }
                }
            }

            return true;
        }

    private:
        const typename AdapterType::Object &m_object;
        const ValidationResults::Path &m_path;
        ValidationResults * const m_results;
        bool * const m_validated;
    };

    /**
     * @brief  Functor to validate against sub-schemas in 'items' constraint
     */
    struct ValidateItems
    {
        ValidateItems(
                const typename AdapterType::Array &arr,
                const ValidationResults::Path &path,
                bool continueOnSuccess,
                bool continueOnFailure,
                bool strictTypes,
                bool strictDateTime,
                ValidationResults *results,
                unsigned int *numValidated,
                bool *validated,
                std::unordered_map<std::string, RegexEngine>& regexesCache,
                bool strictNumbers,
                detail::DepthLimit *depthLimit,
                size_t itemDepth)
          : m_arr(arr),
            m_path(path),
            m_continueOnSuccess(continueOnSuccess),
            m_continueOnFailure(continueOnFailure),
            m_strictTypes(strictTypes),
            m_strictDateTime(strictDateTime),
            m_strictNumbers(strictNumbers),
            m_results(results),
            m_numValidated(numValidated),
            m_validated(validated),
            m_regexesCache(regexesCache),
            m_depthLimit(depthLimit),
            m_itemDepth(itemDepth) { }

        bool operator()(unsigned int index, const Subschema *subschema) const
        {
            // Check that there are more elements to validate
            if (index >= m_arr.size()) {
                return false;
            }

            // Update path
            ValidationResults::Path newPath = m_path;
            newPath.push_back({
                ValidationResults::kArray,
                std::to_string(index)
            });

            // Find array item
            typename AdapterType::Array::const_iterator itr = m_arr.begin();
            itr.advance(index);

            // Validate current array item
            ValidationVisitor validator(*itr, newPath, m_strictTypes, m_strictDateTime, m_results, m_regexesCache, m_strictNumbers,
                m_depthLimit, m_itemDepth);
            if (validator.validateSchema(*subschema)) {
                if (m_numValidated) {
                    (*m_numValidated)++;
                }

                return m_continueOnSuccess;
            }

            if (m_validated) {
                *m_validated = false;
            }

            if (m_results) {
                m_results->pushError(newPath, "Failed to validate item #" + std::to_string(index) +
                    " against corresponding item schema.");
            }

            return m_continueOnFailure;
        }

    private:
        const typename AdapterType::Array &m_arr;
        const ValidationResults::Path &m_path;
        bool m_continueOnSuccess;
        bool m_continueOnFailure;
        bool m_strictTypes;
        bool m_strictDateTime;
        bool m_strictNumbers;
        ValidationResults * const m_results;
        unsigned int * const m_numValidated;
        bool * const m_validated;
        std::unordered_map<std::string, RegexEngine>& m_regexesCache;
        detail::DepthLimit * const m_depthLimit;
        const size_t m_itemDepth;
    };

    /**
     * @brief  Functor to validate value against named JSON types
     */
    struct ValidateNamedTypes
    {
        ValidateNamedTypes(
                const AdapterType &target,
                bool continueOnSuccess,
                bool continueOnFailure,
                bool strictTypes,
                bool strictNumbers,
                bool integralNumbersAreIntegers,
                bool *validated)
          : m_target(target),
            m_continueOnSuccess(continueOnSuccess),
            m_continueOnFailure(continueOnFailure),
            m_strictTypes(strictTypes),
            m_strictNumbers(strictNumbers),
            m_integralNumbersAreIntegers(integralNumbersAreIntegers),
            m_validated(validated) { }

        bool operator()(constraints::TypeConstraint::JsonType jsonType) const
        {
            typedef constraints::TypeConstraint TypeConstraint;

            bool valid = false;

            switch (jsonType) {
            case TypeConstraint::kAny:
                valid = true;
                break;
            case TypeConstraint::kArray:
                valid = m_target.isArray();
                break;
            case TypeConstraint::kBoolean:
                valid = m_target.isBool() || (!m_strictTypes && m_target.maybeBool());
                break;
            case TypeConstraint::kInteger:
                // JSON Schema Draft 6 and later consider a JSON number with
                // a zero fractional part to be an integer regardless of
                // representation, so an exact-integer double satisfies the
                // integer type even in strict mode. Drafts 3 and 4 do not.
                valid = m_target.isInteger() ||
                        (m_integralNumbersAreIntegers && detail::isDoubleAnInteger(m_target)) ||
                        (!m_strictTypes && m_target.maybeInteger());
                break;
            case TypeConstraint::kNull:
                valid = m_target.isNull() || (!m_strictTypes && m_target.maybeNull());
                break;
            case TypeConstraint::kNumber:
                valid = m_target.isNumber() || (!m_strictTypes && m_target.maybeDouble());
                if (valid && m_strictNumbers && !m_target.isInteger()) {
                    double number = 0.0;
                    valid = m_target.asDouble(number) && std::isfinite(number);
                }
                break;
            case TypeConstraint::kObject:
                valid = m_target.isObject();
                break;
            case TypeConstraint::kString:
                valid = m_target.isString();
                break;
            default:
                break;
            }

            if (valid && m_validated) {
                *m_validated = true;
            }

            return (valid && m_continueOnSuccess) || m_continueOnFailure;
        }

    private:
        const AdapterType m_target;
        const bool m_continueOnSuccess;
        const bool m_continueOnFailure;
        const bool m_strictTypes;
        const bool m_strictNumbers;
        const bool m_integralNumbersAreIntegers;
        bool * const m_validated;
    };

    /**
     * @brief  Functor to validate object properties against sub-schemas
     *         defined by a 'patternProperties' constraint
     */
    struct ValidatePatternPropertySubschemas
    {
        ValidatePatternPropertySubschemas(
                const typename AdapterType::Object &object,
                const ValidationResults::Path &path,
                bool continueOnSuccess,
                bool continueOnFailure,
                bool continueIfUnmatched,
                bool strictTypes,
                bool strictDateTime,
                ValidationResults *results,
                std::set<std::string> *propertiesMatched,
                bool *validated,
                std::unordered_map<std::string, RegexEngine>& regexesCache,
                bool strictNumbers,
                detail::DepthLimit *depthLimit,
                size_t memberDepth)
          : m_object(object),
            m_path(path),
            m_continueOnSuccess(continueOnSuccess),
            m_continueOnFailure(continueOnFailure),
            m_continueIfUnmatched(continueIfUnmatched),
            m_strictTypes(strictTypes),
            m_strictDateTime(strictDateTime),
            m_strictNumbers(strictNumbers),
            m_results(results),
            m_propertiesMatched(propertiesMatched),
            m_validated(validated),
            m_regexesCache(regexesCache),
            m_depthLimit(depthLimit),
            m_memberDepth(memberDepth) { }

        template<typename StringType>
        bool operator()(const StringType &patternProperty, const Subschema *subschema) const
        {
            const std::string patternPropertyStr(patternProperty.c_str());

            // It would be nice to store pre-allocated regex objects in the
            // PropertiesConstraint. does internal::regex currently support
            // custom allocators? Anyway, this isn't an issue here, because Valijson's
            // JSON Scheme validator does not yet support custom allocators.
            auto it = m_regexesCache.find(patternPropertyStr);
            if (it == m_regexesCache.end()) {
                it = m_regexesCache.emplace(patternPropertyStr, RegexEngine(patternPropertyStr)).first;
            }

            bool matchFound = false;

            // Recursively validate all matching properties
            typedef const typename AdapterType::ObjectMember ObjectMember;
            for (const ObjectMember m : m_object) {
                if (RegexEngine::search(m.first, it->second)) {
                    matchFound = true;
                    if (m_propertiesMatched) {
                        m_propertiesMatched->insert(m.first);
                    }

                    // Update path
                    ValidationResults::Path newPath = m_path;
                    newPath.push_back({
                        ValidationResults::kObject,
                        m.first
                    });

                    // Recursively validate property's value
                    ValidationVisitor validator(m.second, newPath, m_strictTypes, m_strictDateTime, m_results, m_regexesCache, m_strictNumbers,
                        m_depthLimit, m_memberDepth);
                    if (validator.validateSchema(*subschema)) {
                        continue;
                    }

                    if (m_results) {
                        m_results->pushError(m_path, "Failed to validate against schema associated with pattern '" +
                                patternPropertyStr + "'.");
                    }

                    if (m_validated) {
                        *m_validated = false;
                    }

                    if (!m_continueOnFailure) {
                        return false;
                    }
                }
            }

            // Allow iteration to terminate if there was not at least one match
            if (!matchFound && !m_continueIfUnmatched) {
                return false;
            }

            return m_continueOnSuccess;
        }

    private:
        const typename AdapterType::Object &m_object;
        const ValidationResults::Path &m_path;
        const bool m_continueOnSuccess;
        const bool m_continueOnFailure;
        const bool m_continueIfUnmatched;
        const bool m_strictTypes;
        const bool m_strictDateTime;
        const bool m_strictNumbers;
        ValidationResults * const m_results;
        std::set<std::string> * const m_propertiesMatched;
        bool * const m_validated;
        std::unordered_map<std::string, RegexEngine>& m_regexesCache;
        detail::DepthLimit * const m_depthLimit;
        const size_t m_memberDepth;
    };

    /**
     * @brief  Functor to validate object properties against sub-schemas defined
     *         by a 'properties' constraint
     */
    struct ValidatePropertySubschemas
    {
        ValidatePropertySubschemas(
                const typename AdapterType::Object &object,
                const ValidationResults::Path &path,
                bool continueOnSuccess,
                bool continueOnFailure,
                bool continueIfUnmatched,
                bool strictTypes,
                bool strictDateTime,
                ValidationResults *results,
                std::set<std::string> *propertiesMatched,
                bool *validated,
                std::unordered_map<std::string, RegexEngine>& regexesCache,
                bool strictNumbers,
                detail::DepthLimit *depthLimit,
                size_t memberDepth)
          : m_object(object),
            m_path(path),
            m_continueOnSuccess(continueOnSuccess),
            m_continueOnFailure(continueOnFailure),
            m_continueIfUnmatched(continueIfUnmatched),
            m_strictTypes(strictTypes),
            m_strictDateTime(strictDateTime),
            m_strictNumbers(strictNumbers),
            m_results(results),
            m_propertiesMatched(propertiesMatched),
            m_validated(validated),
            m_regexesCache(regexesCache),
            m_depthLimit(depthLimit),
            m_memberDepth(memberDepth) { }

        template<typename StringType>
        bool operator()(const StringType &propertyName, const Subschema *subschema) const
        {
            const std::string propertyNameKey(propertyName.c_str());
            const typename AdapterType::Object::const_iterator itr = m_object.find(propertyNameKey);
            if (itr == m_object.end()) {
                return m_continueIfUnmatched;
            }

            if (m_propertiesMatched) {
                m_propertiesMatched->insert(propertyNameKey);
            }

            // Update path
            ValidationResults::Path newPath = m_path;
            newPath.push_back({
                ValidationResults::kObject,
                propertyNameKey
            });

            // Recursively validate property's value
            ValidationVisitor validator(itr->second, newPath, m_strictTypes, m_strictDateTime, m_results, m_regexesCache, m_strictNumbers,
                m_depthLimit, m_memberDepth);
            if (validator.validateSchema(*subschema)) {
                return m_continueOnSuccess;
            }

            if (m_results) {
                m_results->pushError(m_path, "Failed to validate against schema associated with property name '" +
                        propertyNameKey + "'.");
            }

            if (m_validated) {
                *m_validated = false;
            }

            return m_continueOnFailure;
        }

    private:
        const typename AdapterType::Object &m_object;
        const ValidationResults::Path &m_path;
        const bool m_continueOnSuccess;
        const bool m_continueOnFailure;
        const bool m_continueIfUnmatched;
        const bool m_strictTypes;
        const bool m_strictDateTime;
        const bool m_strictNumbers;
        ValidationResults * const m_results;
        std::set<std::string> * const m_propertiesMatched;
        bool * const m_validated;
        std::unordered_map<std::string, RegexEngine>& m_regexesCache;
        detail::DepthLimit * const m_depthLimit;
        const size_t m_memberDepth;
    };

    /**
     * @brief  Functor to validate schema-based dependencies
     */
    struct ValidateSchemaDependencies
    {
        ValidateSchemaDependencies(
                const typename AdapterType::Object &object,
                const ValidationResults::Path &path,
                ValidationVisitor &validationVisitor,
                ValidationResults *results,
                bool *validated)
          : m_object(object),
            m_path(path),
            m_validationVisitor(validationVisitor),
            m_results(results),
            m_validated(validated) { }

        template<typename StringType>
        bool operator()(const StringType &propertyName, const Subschema *schemaDependency) const
        {
            const std::string propertyNameKey(propertyName.c_str());
            if (m_object.find(propertyNameKey) == m_object.end()) {
                return true;
            }

            if (!m_validationVisitor.validateSchema(*schemaDependency)) {
                if (m_validated) {
                    *m_validated = false;
                }
                if (m_results) {
                    m_results->pushError(m_path, "Failed to validate against dependent schema.");
                } else {
                    return false;
                }
            }

            return true;
        }

    private:
        const typename AdapterType::Object &m_object;
        const ValidationResults::Path &m_path;
        ValidationVisitor &m_validationVisitor;
        ValidationResults * const m_results;
        bool * const m_validated;
    };

    /**
     * @brief  Functor that can be used to validate one or more subschemas
     *
     * This functor is designed to be applied to collections of subschemas
     * contained within 'allOf', 'anyOf' and 'oneOf' constraints.
     *
     * The return value depends on whether a given schema validates, with the
     * actual return value for a given case being decided at construction time.
     * The return value is used by the 'applyToSubschemas' functions in the
     * AllOfConstraint, AnyOfConstraint and OneOfConstraint classes to decide
     * whether to terminate early.
     *
     * The functor uses output parameters (provided at construction) to update
     * validation state that may be needed by the caller.
     */
    struct ValidateSubschemas
    {
        ValidateSubschemas(
                const AdapterType &adapter,
                const ValidationResults::Path &path,
                bool continueOnSuccess,
                bool continueOnFailure,
                ValidationVisitor &validationVisitor,
                ValidationResults *results,
                unsigned int *numValidated,
                bool *validated)
          : m_adapter(adapter),
            m_path(path),
            m_continueOnSuccess(continueOnSuccess),
            m_continueOnFailure(continueOnFailure),
            m_validationVisitor(validationVisitor),
            m_results(results),
            m_numValidated(numValidated),
            m_validated(validated) { }

        bool operator()(unsigned int index, const Subschema *subschema) const
        {
            if (m_validationVisitor.validateSchema(*subschema)) {
                if (m_numValidated) {
                    (*m_numValidated)++;
                }

                return m_continueOnSuccess;
            }

            if (m_validated) {
                *m_validated = false;
            }

            if (m_results) {
                m_results->pushError(m_path,
                        "Failed to validate against child schema #" + std::to_string(index) + ".");
            }

            return m_continueOnFailure;
        }

    private:
        const AdapterType &m_adapter;
        const ValidationResults::Path &m_path;
        bool m_continueOnSuccess;
        bool m_continueOnFailure;
        ValidationVisitor &m_validationVisitor;
        ValidationResults * const m_results;
        unsigned int * const m_numValidated;
        bool * const m_validated;
    };

    /**
     * @brief  Callback function that passes a visitor to a constraint.
     *
     * @param  constraint  Reference to constraint to be visited
     * @param  visitor     Reference to visitor to be applied
     *
     * @return  true if the visitor returns successfully, false otherwise.
     */
    static bool validationCallback(const constraints::Constraint &constraint, ValidationVisitor<AdapterType, RegexEngine> &visitor)
    {
        return constraint.accept(visitor);
    }

    /// The JSON value being validated
    AdapterType m_target;

    /// Vector of strings describing the current object path
    ValidationResults::Path m_path;

    /// Optional pointer to a ValidationResults object to be populated
    ValidationResults *m_results;

    /// Option to use strict type comparison
    bool m_strictTypes;

    /// Option to parse date/time values strictly, according to RFC-3999
    bool m_strictDateTime;

    /// Option to require finite values for the number type
    bool m_strictNumbers;

    /// Cached regex objects for pattern constraint
    std::unordered_map<std::string, RegexEngine>& m_regexesCache;

    /// Optional pointer to the limit on the nesting depth of the target
    detail::DepthLimit *m_depthLimit;

    /// Number of arrays and objects that the target is nested in
    size_t m_depth;
};

}  // namespace valijson

#ifdef _MSC_VER
#pragma warning( pop )
#endif
