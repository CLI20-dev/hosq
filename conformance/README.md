# External Conformance & Interoperability Suites

This directory is intentionally separate from `tests/` (which holds fast, self-contained C++ unit tests). It verifies `hosq` codecs against official external specification corpora and independent reference implementations:

| Format | External Suite / Reference | Script |
|---|---|---|
| **All 7 Formats (Schema Matrix)** | Canonical `matrix/cases.json` → auto-generated nested `struct`s (`gen_matrix.py`) → Read → Write → independent Python reference validation | `gen_matrix.py`, `check_matrix.py` |
| **CBOR** | RFC 8949 `cbor/test-vectors` (`appendix_a.json`) + Python `cbor2` | `check_cbor.py` |
| **FlexBuffers** | Google `flatbuffers` (`flatbuffers.flexbuffers`) bidirectional interop | `check_flexbuffers.py` |
| **YAML 1.2** | `yaml/yaml-test-suite` (`data` branch) (every input marked `error` must be rejected) + `PyYAML` bidirectional interop | `check_yaml.py` |

TOML 1.0 (`toml-lang/toml-test`) and MessagePack / BSON / TOML / JSON writer byte-level interop remain wired in `flake.nix` under `checks.format-conformance`.

## Running via Nix

```bash
nix flake check
```

Or interactively inside the conformance devShell:

```bash
nix develop .#conformance
clang++ -std=c++20 -O1 -Iinclude conformance/probe.cpp -o /tmp/hosq_probe
python3 conformance/check_cbor.py /tmp/hosq_probe "$HOSQ_CBOR_CORPUS"
python3 conformance/check_flexbuffers.py /tmp/hosq_probe
python3 conformance/check_yaml.py /tmp/hosq_probe "$HOSQ_YAML_CORPUS"
```
