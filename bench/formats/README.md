# Multi-Format Benchmarks (`nix run .#bench-formats`)

Benchmarks comparing HOSQ's non-JSON format readers and writers against
well-known C++ libraries on a shared 512-record structured workload
([`workload.hh`](workload.hh)).

## Usage

```bash
# Run all 6 format benchmarks
nix run .#bench-formats

# List available formats
nix run .#bench-formats -- --list

# Run a subset of formats with Google Benchmark flags
nix run .#bench-formats -- toml yaml -- --benchmark_min_time=0.5s
```

## Formats & Competitors

| Format | HOSQ | Competitors (from pinned `nixpkgs`) |
|---|---|---|
| **TOML** | `hosq::toml::{Reader,Writer}` | `tomlplusplus` (`toml++`) |
| **YAML** | `hosq::yaml::{Reader,Writer}` | `rapidyaml` (`ryml`), `yaml-cpp` |
| **MessagePack** | `hosq::msgpack::{Reader,Writer}` | `msgpack-cxx` |
| **CBOR** | `hosq::cbor::{Reader,Writer}` | `libcbor`, `nlohmann::json` (`from_cbor`/`to_cbor`) |
| **BSON** | `hosq::bson::{Reader,Writer}` | MongoDB `libbson` (`mongoc`) |
| **FlexBuffers** | `hosq::flexbuffers::{Reader,Writer}` | Google `flatbuffers::flexbuffers` |

## Workload & Verification

Each benchmark decodes and encodes a 512-record document (`records` array of
objects with `active`, `count`, `id`, `name`, `ratio`, and 4-element `scores`
array) into/from owned C++ structs.

Before timing begins, every decode and encode benchmark verifies a semantic
checksum over all decoded fields (and round-trip decodes encoded output) so
comparisons reflect equivalent work.

## Glaze audit and per-format sources

See [the same-input, typed HOSQ vs Glaze audit](glaze-review/README.md).
