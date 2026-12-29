# Exact `multipleOf` checks for large numbers

When a schema has a positive integer divisor, its numeric target passes `multipleOf` if dividing the target by that divisor would give an integer. Valijson checks this with a remainder. Even when the target arrives as a `double`, the divisor stays an integer throughout the check. [Implementation](include/valijson/validation_visitor.hpp#L54)

## Where rounding caused a false match

The target `9223372036854775808.0` is exactly 2⁶³, one past `INT64_MAX`. Casting it to `int64_t` would cause undefined behavior. The old fallback used `std::fmod` after converting the divisor to `double`. On binary64, the divisor `9007199254740993` (2⁵³ + 1) rounds to `9007199254740992` (2⁵³). The remainder was zero for the rounded divisor, so validation incorrectly passed.

## How the exact check works

1. **Check the inputs.** A nonpositive divisor or a fractional or non-finite target fails the integer divisibility check. An integral target in the signed 64-bit range can use integer remainder directly. The range check uses 2⁶³ as the exclusive upper bound because converting `INT64_MAX` to binary64 rounds up to 2⁶³.
2. **Split the magnitude.** For an integral target outside the signed 64-bit range, `std::frexp` expresses its absolute value as a fraction times a power of two. The code scales the fraction by 2⁵³ on binary64 to recover its exact integer significand and subtracts 53 from the exponent. The result has the form `s × 2^k`, where the significand `s` fits in `uint64_t` and the shift `k` is nonnegative. Taking the absolute value works because divisibility is the same for either sign.
3. **Cancel powers of two.** While `k > 0` and the divisor is even, halve the divisor and decrement `k`. Call the resulting divisor `r`.
4. **Check the significand.** Return whether `s % r == 0`. The full target can be larger than any 64-bit integer because only its significand enters the remainder operation.

## Why cancellation preserves the answer

Each loop iteration divides the target and the divisor by two, keeping the quotient identical. The loop ends in one of two cases.

- **The shift is zero.** The reduced target is `s`, so the check is directly `s % r == 0`.
- **The divisor is odd.** Every remaining factor of two in the target is coprime to `r`. Multiplying `s` by those factors cannot add any factors of `r`, so `r` divides `s × 2^k` exactly when it divides `s`.

For the original regression, the target 2⁶³ splits into `s = 2^52` and `k = 11`.

| Divisor | After cancellation                       | Result                                         |
| ------- | ---------------------------------------- | ---------------------------------------------- |
| 2⁵³ + 1 | The divisor is odd, so it stays 2⁵³ + 1. | 2⁵² has a nonzero remainder. Validation fails. |
| 2⁵³     | Cancel 11 factors of two, leaving 2⁴².   | 2⁵² is divisible by 2⁴². Validation passes.    |

The algorithm is exact for the numeric value the adapter supplies. Any rounding that occurred while parsing the target is already reflected in that value. Schemas with fractional divisors use a separate floating-point check. [Boundary tests](tests/test_integer_type.cpp#L88) · [Large-divisor regression](tests/test_integer_type.cpp#L118)
