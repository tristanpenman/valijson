# OSS-Fuzz Issues for Valijson

This list was compiled from the public OSS-Fuzz Issue Tracker search for `valijson` and the corresponding public issue pages on 2027-01-01.

Source listing: <https://issues.oss-fuzz.com/issues?q=valijson>

Some C++ symbols are truncated in the Issue Tracker's displayed title or crash-state text. Follow the issue links for the full tracker entry, detailed report, and reproducer links where available.

## Summary

- Open issues still needing attention: 8 (down from 9 in the 2026-11-24 snapshot)
- Issues verified since the previous snapshot: 1 ([524158373](https://issues.oss-fuzz.com/issues/524158373))
- Issues closed as not reproducible since the previous snapshot: 0

## Open Issues

| Issue                                                     | Status | Priority | Finding                         | Engine / job                         | Crash state                                                                                                                                                             |
| --------------------------------------------------------- | ------ | -------- | ------------------------------- | ------------------------------------ | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| [541577186](https://issues.oss-fuzz.com/issues/541577186) | New    | P2       | Stack-overflow                  | libFuzzer / libfuzzer_asan_valijson  | `std::__1::__wrap_iter<char const*> std::__1::basic_regex<char, std::__1::regex_t` (x3)                                                                                 |
| [490886677](https://issues.oss-fuzz.com/issues/490886677) | New    | P2       | Stack-overflow                  | honggfuzz / honggfuzz_asan_valijson  | `fuzzer`                                                                                                                                                                |
| [444637784](https://issues.oss-fuzz.com/issues/444637784) | New    | P2       | Timeout (exceeds 60 secs)       | libFuzzer / libfuzzer_ubsan_valijson | `fuzzer` (flagged flaky / Unreproducible 2026-11-15)                                                                                                                    |
| [444619048](https://issues.oss-fuzz.com/issues/444619048) | New    | P2       | Stack-overflow                  | honggfuzz / honggfuzz_asan_valijson  | `std::__1::__wrap_iter<char const*> std::__1::basic_regex<char, std::__1::regex_t` / `std::__1::__wrap_iter<char const*> std::__1::basic_regex<char, std::__1::regex_t` |
| [444583510](https://issues.oss-fuzz.com/issues/444583510) | New    | P2       | Stack-overflow                  | libFuzzer / libfuzzer_msan_valijson  | `std::__1::__match_char<char>::~__match_char`                                                                                                                           |
| [441210575](https://issues.oss-fuzz.com/issues/441210575) | New    | P2       | Stack-overflow                  | libFuzzer / libfuzzer_msan_valijson  | `std::__1::__begin_marked_subexpression<char>::~__begin_marked_subexpression` / `std::__1::__empty_state<char>::~__empty_state`                                         |
| [428754690](https://issues.oss-fuzz.com/issues/428754690) | New    | P2       | Stack-overflow                  | libFuzzer / libfuzzer_msan_valijson  | `std::__1::__owns_two_states<char>::~__owns_two_states` / `std::__1::__alternate<char>::~__alternate`                                                                   |
| [422513162](https://issues.oss-fuzz.com/issues/422513162) | New    | P2       | Out-of-memory (exceeds 2560 MB) | libFuzzer / libfuzzer_ubsan_valijson | `fuzzer`                                                                                                                                                                |

## Recently Verified Issues

The Issue Tracker currently reports 37 Valijson issues as verified, up from 36 in the 2026-11-24 snapshot. Of the issues below, 524158373 was verified on 2026-11-29 and the others were verified in June 2026.

| Issue                                                     | Status   | Priority | Finding        | Engine / job                         | Crash state                                                                                                                                                             |
| --------------------------------------------------------- | -------- | -------- | -------------- | ------------------------------------ | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| [524158373](https://issues.oss-fuzz.com/issues/524158373) | Verified | P2       | Stack-overflow | libFuzzer / libfuzzer_ubsan_valijson | `valijson::Subschema const* valijson::SchemaParser::makeOrReuseSchema<valijson::a`                                                                                      |
| [492643990](https://issues.oss-fuzz.com/issues/492643990) | Verified | P2       | Stack-overflow | libFuzzer / libfuzzer_ubsan_valijson | `std::__1::basic_string<char, std::__1::char_traits<char>, std::__1::allocator<ch` / `bool valijson::ValidationVisitor<valijson::adapters::GenericRapidJsonAdapter<rap` |
| [484281247](https://issues.oss-fuzz.com/issues/484281247) | Verified | P2       | Stack-overflow | libFuzzer / libfuzzer_ubsan_valijson | `HandleDynamicTypeCacheMiss` / `valijson::ValidationVisitor<valijson::adapters::GenericRapidJsonAdapter<rapidjso`                                                       |
| [473895988](https://issues.oss-fuzz.com/issues/473895988) | Verified | P2       | Stack-overflow | libFuzzer / libfuzzer_ubsan_valijson | `std::__1::basic_string<char, std::__1::char_traits<char>, std::__1::allocator<ch` / `rapidjson::GenericMemberIterator<false, rapidjson::UTF8<char>, rapidjson::Memory` |
| [462677906](https://issues.oss-fuzz.com/issues/462677906) | Verified | P2       | Stack-overflow | libFuzzer / libfuzzer_msan_valijson  | `valijson::adapters::GenericRapidJsonAdapter<rapidjson::GenericValue<rapidjson::U`                                                                                      |
| [445208680](https://issues.oss-fuzz.com/issues/445208680) | Verified | P2       | Stack-overflow | libFuzzer / libfuzzer_msan_valijson  | `valijson::constraints::OneOfConstraint valijson::SchemaParser::makeOneOfConstrai` / `void valijson::SchemaParser::populateSchema<valijson::adapters::GenericRapidJson` |
| [379425187](https://issues.oss-fuzz.com/issues/379425187) | Verified | P2       | Stack-overflow | libFuzzer / libfuzzer_ubsan_valijson | `void valijson::SchemaParser::populateSchema<valijson::adapters::GenericRapidJson` / `valijson::Subschema const* valijson::SchemaParser::makeOrReuseSchema<valijson::a` |
| [377356089](https://issues.oss-fuzz.com/issues/377356089) | Verified | P2       | Stack-overflow | libFuzzer / libfuzzer_ubsan_valijson | `valijson::ValidationVisitor<valijson::adapters::GenericRapidJsonAdapter<rapidjso` / `valijson::Subschema::apply`                                                       |

## Obsolete Issues

| Issue                                                   | Status   | Priority | Finding | Engine / job                         | Crash state |
| ------------------------------------------------------- | -------- | -------- | ------- | ------------------------------------ | ----------- |
| [42519248](https://issues.oss-fuzz.com/issues/42519248) | Obsolete | P2       | Abrt    | libFuzzer / libfuzzer_ubsan_valijson | `NULL`      |
