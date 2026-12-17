# External Conformance & Interoperability Suites

This directory is intentionally separate from `tests/` (which holds fast, self-contained C++ unit tests). It verifies `hosq` codecs against official external specification corpora and independent reference implementations:

| Format | External Suite / Reference | Script |
|---|---|---|
| **All 7 Formats (Schema and DOM Matrix)** | Checked-in per-case C++ headers and wire inputs → HOSQ Read → Write → independent Python reference validation | `gen_matrix.py`, `check_matrix.py` |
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
them in each applicable format. For YAML, CI checks all valid streams against the upstream
`test.event` files, including document boundaries, node kinds, scalar text,
expanded tags and nesting. Aliases are expanded to match Reader traversal.
The single-document API must also match every available JSON value and reject
streams containing zero or multiple documents. Both entry points must reject
every marked invalid input.

## Running the checks

Each format job runs its sanitizer-enabled unit tests, upstream corpus and
typed, DOM and invalid-input checks. The `cross-format` job runs shared
format tests and writer interoperability checks. The `core` job covers
common types, pipelines and matcher compile boundaries.

From the repository root, choose a single format, the writer checks or the full suite.
Replace `x86_64-linux` with your Nix system on other platforms.

```sh
nix build --no-link -L .#checks.x86_64-linux.conformance-json
nix build --no-link -L .#checks.x86_64-linux.writer-interop
nix build --no-link -L .#checks.x86_64-linux.format-conformance
```

## Editing matrix cases

Add one source file per case, using its ID as the filename stem:

- `matrix/cases/valid/<id>.json` holds a schema and an input value. Fields may specify `"presence": "required"`, `"optional"` (the default), or `"default"` with an explicit `default` value. Set `typed_expected` when the schema transforms the input, such as by supplying missing defaults.
- `matrix/cases/schema-invalid/<id>.json` holds a value and the `target_case` whose schema must reject it.
- `matrix/cases/wire-invalid/<format>/<id>.<format>` holds the exact bytes to reject. Edit the malformed text or binary directly. For a pinned upstream input, use `<id>.source.json` to identify the original file or BSON corpus entry. The generator copies its bytes into the fixture for that format.

From the repository root, regenerate fixtures after editing a case or updating a pinned corpus:

```sh
nix run .#generate-cases
```

Commit the resulting `matrix/generated/` changes with the source change. Each case has its own directory containing `case.hh`, `case.json` (the expected values or rejection and provenance), and `input.<format>` for each applicable format. Binary inputs are stored as raw bytes. Schema-invalid headers use the target case’s schema. Wire-invalid headers select the reader for syntax validation.

The matrix runner compiles these headers and reads the checked-in inputs directly.
Each valid input also passes through `hosq::parse<Reader>(doc)` after
`doc.assign(input)` on a `hosq::Document<>`. An independent decoder checks its serialized value against the
original input. Schema-invalid inputs round-trip through the DOM, while malformed
wire inputs must fail both the wire validator and DOM parse. DOM round-trips also cover non-string map keys for formats that support them.
 To verify reproducibility independently of the tests, generate into an empty directory with `nix run .#generate-cases -- --output-dir <directory>` and compare it with `conformance/matrix/generated/`.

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
