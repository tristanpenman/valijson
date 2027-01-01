# URI resolution

`valijson::internal::uri::resolveRelativeUri` resolves URI references against a base resolution scope as defined in RFC 3986, section 5.2. `tests/test_uri.cpp` covers all normal and abnormal examples from RFC 3986, section 5.4, plus Valijson-specific cases.

## Relative paths

RFC 3986 requires an absolute base URI. Valijson also resolves references against relative resolution scopes, such as the relative path of a schema file. Paths that do not start with `/` keep the previous Valijson normalisation instead of RFC 3986, section 5.2.4:

- Leading `..` segments are kept, so `../common.json` resolved against `schemas/a.json` is `common.json`, and `../../common.json` is `../common.json`. Under RFC 3986, the latter would become `/common.json`.
- Empty segments are dropped, e.g. `x//y` resolved against `schemas/a.json` is `schemas/x/y`.
- A path whose segments all cancel out becomes `/`, e.g. `../` resolved against `a/b` (see `RelativeScopeCollapsingToEmptyPath`).

This also applies to the paths of URIs without an authority, such as `tag:` URIs and URNs.

## Absolute-reference normalization policy

RFC 3986 resolution removes dot segments from the path of an absolute reference. For example, resolving `http://x/a/../b` produces `http://x/b`. `resolveRelativeUri` returns absolute references unchanged, and so do its callers in `SchemaParser`, which pass absolute references through without resolving them. Before changing this, decide whether absolute references should be normalised: it would also change the URIs passed to the `fetchDoc` callback.
