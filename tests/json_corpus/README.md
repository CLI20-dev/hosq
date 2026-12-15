# Strict JSON corpus

CI checks all 318 `test_parsing` inputs from
[JSONTestSuite at the pinned revision](https://github.com/nst/JSONTestSuite/tree/1ef36fa01286573e846ac449e8683f8833c5b26a/test_parsing)
through `json::Reader<json::ParseOption().check_duplication(true)>` and
the `decode::dom` pipeline. The 95 `y_` inputs are positive grammar cases. HOSQ rejects two of
them with `duplicate_member` under its unique-key policy. RFC 8259 recommends
unique object names. All 188 `n_` inputs must be rejected. The runner reports
the outcomes for the 35 implementation-defined `i_` inputs.
[RFC 8259, section 4](https://www.rfc-editor.org/rfc/rfc8259#section-4)

For all 24 positive homogeneous numeric arrays (including empty arrays),
the test decodes typed values with the same checked reader and writes them with
`CompactWriter`. Python's JSON parser independently checks the output grammar,
integer and real token categories, and values, including binary64 signed zero.
This test exercises the strict JSON profile. JSON5 and JSONC have separate
input grammars.

To reproduce from the repository root, use a local checkout of the pinned
revision and a C++20 compiler:

```sh
mkdir -p build/json-corpus
clang++ -std=c++20 -O2 -Iinclude tests/json_corpus/probe.cpp -o build/json-corpus/probe
python3 tests/json_corpus/check.py build/json-corpus/probe /path/to/JSONTestSuite/test_parsing
```
