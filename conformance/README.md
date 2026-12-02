# External Conformance & Interoperability Suites

This directory is intentionally separate from `tests/` (which holds fast, self-contained C++ unit tests). It verifies `hosq` codecs against official external specification corpora and independent reference implementations:

| Format | External Suite / Reference | Script |
|---|---|---|
| **All 7 Formats (Schema Matrix)** | Canonical `matrix/cases.json` → auto-generated nested `struct`s (`gen_matrix.py`) → Read → Write → independent Python reference validation | `gen_matrix.py`, `check_matrix.py` |
| **JSON** | `nst/JSONTestSuite/test_parsing`, including implementation-defined inputs | `tests/json_corpus/check.py` |
| **TOML 1.0** | `toml-lang/toml-test` 1.0 manifest, valid values and invalid syntax | `tests/support/check_toml_conformance.py` |
| **MessagePack** | Every upstream wire encoding in `kawanet/msgpack-test-suite`, decoded against Python `msgpack` | `check_msgpack.py` |
| **BSON** | Wire acceptance and rejection for MongoDB's BSON corpus, plus decoded values compared with canonical and converted Extended JSON. The four noncanonical encodings rejected by HOSQ are counted separately. | `check_bson.py` |
| **CBOR** | RFC 8949 `cbor/test-vectors` (`appendix_a.json`) + Python `cbor2` | `check_cbor.py` |
| **FlexBuffers** | Google’s pinned `tests/py_flexbuffers_test.py`, including the golden buffer, plus local bidirectional interop | `check_flexbuffers.py` |
| **YAML 1.2** | `yaml/yaml-test-suite` (`data` branch) (every input marked `error` must be rejected) + `PyYAML` bidirectional interop | `check_yaml.py` |

The check also runs byte-level writer interop for MessagePack, BSON, TOML and JSON.
For FlexBuffers, the checker runs Google's Python tests and captures the bytes they
pass to `flatbuffers.flexbuffers.Loads`, including snapshots before and after
in-place mutations. HOSQ decodes each distinct buffer and compares the value with
Google's decoder. The checker also sends each distinct JSON-compatible value
through HOSQ Writer and reads the output with Google's decoder. The upstream
test count includes tests of Python-specific APIs. The reader and writer counts
measure inputs that actually exercise HOSQ.

The native suites use the original upstream inputs. The schema matrix imports values
with distinct representable shapes from the same pinned sources and re-encodes
them in each applicable format. For YAML, CI requires every valid input with a single JSON reference
to match its expected value and every marked invalid input to be rejected.
For single documents without a JSON reference, CI compares node kinds, scalar
text, expanded tags and nesting against the upstream `test.event` stream,
expanding aliases to match Reader traversal. It reports acceptance and
rejection separately for empty and multi-document streams.

## Running via Nix

```bash
nix flake check
```

Or interactively inside the conformance devShell:

```bash
nix develop .#conformance
clang++ -std=c++20 -O1 -Iinclude conformance/probe.cpp -o /tmp/hosq_probe
python3 conformance/check_cbor.py /tmp/hosq_probe "$HOSQ_CBOR_CORPUS"
python3 conformance/check_msgpack.py /tmp/hosq_probe "$HOSQ_MSGPACK_CORPUS"
python3 conformance/check_flexbuffers.py /tmp/hosq_probe "$HOSQ_FLATBUFFERS_CORPUS"
python3 conformance/check_yaml.py /tmp/hosq_probe "$HOSQ_YAML_CORPUS"
```
