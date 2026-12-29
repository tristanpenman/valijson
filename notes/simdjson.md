# simdjson integer precision in validation

Valijson can treat distinct integers as equal when using the simdjson DOM adapter. A focused check confirmed that a schema with `"const": 9223372036854775808` accepted the instance `9223372036854775809`. Both integers are represented exactly in the simdjson DOM as `uint64_t`, but they round to the same `double`. [Adapter number handling](../include/valijson/adapters/simdjson_adapter.hpp#L444)

## Where precision is lost

The adapter exposes DOM integers above `INT64_MAX` as doubles because its signed integer accessor returns `int64_t`. The shared `BasicAdapter::equalTo()` also compares numbers as doubles, even when both adapters can provide exact signed integers. This means the shared comparison can lose integer precision even below `INT64_MAX`. [Shared equality](../include/valijson/internal/basic_adapter.hpp#L513)

The confirmed `const` failure also matters for `enum`, which uses the same equality path, and `uniqueItems`, which can reject an array containing two distinct integers that round to the same value. The recursive equality checks use the same comparison for values inside arrays and objects. [Validation visitor](../include/valijson/validation_visitor.hpp)

## Proposed fix

1. Add an optional exact integer accessor to the adapter interface that can return signed or unsigned 64-bit values. Give it a default implementation so existing custom adapters still compile. For simdjson, read the DOM's integer types with `get_int64()` and `get_uint64()`.
2. Use exact integers when comparing two numeric operands in either type-checking mode. Check the sign before comparing signed and unsigned values. Preserve existing weak-mode string coercion.
3. For a mixed integer and double comparison, require the double to be finite, integral, and in range for the integer type before casting it. Use exclusive upper bounds of 2⁶³ for `int64_t` and 2⁶⁴ for `uint64_t`. This preserves equality between values such as `1` and `1.0`.

Keep the existing floating-point accessors for callers that request a double. Exact integer comparisons across different adapters depend on each adapter exposing the integer it holds. Numeric bounds and `multipleOf` use separate code paths.

## Regression coverage

- With `const` or a single-entry `enum` set to `9223372036854775808`, accept that value and reject `9223372036854775809`.
- With `uniqueItems: true`, accept an array containing both values and reject one containing the same value twice.
- Cover nested values, integer-to-double equality, and comparisons near `INT64_MAX` and `UINT64_MAX`.
- Regenerate the nlohmann bundled header after changing shared adapter code. Confirm the full test suite still passes. [simdjson adapter tests](../tests/test_simdjson_adapter.cpp#L415)

The README already describes the conversion to double. While the limitation remains, the documentation should also name the affected equality keywords. [README](../README.md#L500)

## OSS-Fuzz reports

- [OSS-Fuzz issue 600397387](https://issues.oss-fuzz.com/issues/600397387)
- [OSS-Fuzz issue 600518824](https://issues.oss-fuzz.com/issues/600518824)
