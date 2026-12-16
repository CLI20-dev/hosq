# Benchmark inputs and workloads

For a single case, follow the
[quick start](../README.md#run-one-case). The full suite uses verified inputs
even when you have edited the standalone copies.

## Reading a case

- `main.cc` loads the input and registers each library. [load_document.hh](workloads/load_document.hh)
  handles document schemas and geographic data. [load_profile.hh](workloads/load_profile.hh)
  handles the seven record profiles.
- `bench_<library>.hh` contains the timed loops. [consume.hh](consume.hh)
  receives each result.
- `verify/*_records.hh` extracts profile fields into a common record for
  comparison. For example, [nlohmann_records.hh](verify/nlohmann_records.hh)
  reads the `records` array from a JSON tree.

## Checking results

Before timing, `verify_read` checks a decoded sample. `verify_write` encodes
a sample and reads it back with the format's reference adapter. Each check
compares the SHA-256 digest of the decoded value with the expected digest.
[Case](case.hh) calls the same target twice. A single callback runs its loop
once for verification. Google Benchmark then controls the timed iterations.
[consume](consume.hh) selects the callback or the optimizer barrier
at compile time. The timer never includes hashing or decoding a sample output.

These checks catch missing fields and truncated arrays when they change
the decoded value. They do not measure when a reader materializes each
value. Timed reads stop at the returned model, tree or view, including its
destruction. Traversing a borrowed view or decoding a deferred string during
verification adds no time to the reported read.

[Value comparison](verify/value.hh) sorts object keys, preserves array order
and treats integral floating-point values such as 180.0 like 180. It hashes
the resulting CBOR representation with CommonCrypto on macOS or OpenSSL
on Linux. The `wire-<case>` fingerprint separately identifies the input bytes.

## Benchmark inputs

The first build prepares dependencies and verifies the 98 inputs in
`build/bench/read`. Subsequent builds reuse the cache. `make clean` removes only
the executable link.

Run these commands inside a built case directory. Set `HOSQ_BENCH_SEED`
to shuffle keys before timing.

```sh
./main --benchmark_list_tests
HOSQ_BENCH_SEED=0 ./main --benchmark_filter='/read-fresh/'
./main --benchmark_filter='/write-fresh/'
```

Run the remaining commands from the repository root.

## Local dependencies

`./bench/setup.sh` verifies each downloaded archive against
[dependencies.lock](dependencies.lock). Sources, build trees and the install
prefix live under the ignored `bench/.deps/` directory. Google Benchmark,
simdjson, rapidyaml, libcbor and libbson build there. CMake compiles
`yyjson.c` with the suite. Glaze, nlohmann/json, toml++, msgpack-cxx and
FlexBuffers use headers directly. The compiler targets the CPU detected by
Clang with `-O3 -DNDEBUG`. Rerun setup after changing machines or toolchains.

Each invocation sets the build environment for its child processes. Setup
reuses the dependencies when the toolchain, CPU flags, setup script and
lock files match. For other commands, run `./bench/setup.sh -- command args...`
from the repository root. Check `build/bench/compile_commands.json` and
`bench/.deps/build/<library>/compile_commands.json` for compiler flags.

The build uses two geographic sources, 12 conversions and 84 synthetic
inputs. Only the geographic sources are checked in as runtime fixtures.
Verify standard bytes with the following command.

```sh
python3 bench/support/workloads/fixtures.py build/bench/read
```

## Key order

| Run setting | Bytes passed to the readers |
|---|---|
| No setting | File as supplied. The standard record profiles already use seed 0. |
| `HOSQ_BENCH_ORDER=ordered` | Source order for documents and declared field order for records |
| `HOSQ_BENCH_ORDER=shuffled` | Shuffle object keys with seed 0 |
| `HOSQ_BENCH_SEED=42` | Shuffle with an explicit unsigned 32-bit seed |

HOSQ and Glaze declare fields in the same order as the ordered source,
including nested structs. All seven record profiles use `active`, `count`,
`id`, `name`, `ratio`, `samples`, `scores`. Shuffling changes input keys
only. Dynamic maps follow each library's container ordering.

Ordered and shuffled runs use the same encoder outside timing. They keep
array elements in place. Writers may impose their own order, particularly
for sorted FlexBuffers keys and TOML tables. The write loop measures the
library's normal output order. Inspect the `wire-<case>` fingerprint to check
whether two inputs actually differ.

Before timing, each writer reads the input into its own model and verifies
a sample output. Typed writers serialize records and DOM writers serialize
native trees. libbson and FlatBuffers walk verified views to rebuild the output
inside the loop. Each iteration includes output allocation and release.
MessagePack and FlexBuffers start with zero buffer capacity.

To save both sets after building a case with Make, run from the repository root
and choose new output directories.

```sh
python3 bench/support/workloads/fixtures.py build/ordered --ordered
python3 bench/support/workloads/fixtures.py build/shuffled --seed 42
HOSQ_BENCH_INPUTS="$PWD/build/shuffled" bench/json/station-window/main
```

Each directory contains 98 files under `<format>/<case>/input.<format>`.
`HOSQ_BENCH_INPUTS` overrides local case files and the default fixture root.
Leave order and seed unset to time those exact bytes. The SHA-256 manifest
covers only the standard inputs.

## Reading the results

Every case registers `hosq` (typed) and `hosq-dom`. The `-trusted` read
variants use `ReaderWithoutUtf8Check` and the `-write-trusted` variants use
`WriterWithoutUtf8Check`. Only UTF-8 checks change. Duplicate-key
policy stays the same. All readers see the same bytes in one run.

The JSON suite measures nine reads and eight writes for each of the 14
inputs (238 measurements per run). The simdjson read includes a fresh
parser and an input copy. The yyjson read ends with DOM destruction.
Repeating with a different seed repeats the suite.

## Document workloads

The primary suite compares five deterministic schemas and two geographic datasets in all seven formats.
Each case defines its own models in `bench_glaze.hh` and `bench_hosq.hh` where supported.
The build prepares a shared fixture for each document and format. See [benchmark inputs](#benchmark-inputs).

| Document | Shape and scale |
|---|---|
| service-config | One small configuration with a nested listener, retry policy and origin strings |
| station-window | A station identifier and timestamp with three columns of 2,048 floating-point or integer values |
| order-ledger | 128 orders with a variable number of nested line items and integer currency amounts |
| translation-map | Locale metadata and 64 dynamic message keys mapped to Japanese strings |
| route-network | Two collections containing 96 stops and 24 routes connected by stop codes |

## Large JSON documents

All seven formats share these two JSON sources. Every adapter receives the same
values, and all readers in a format receive the same bytes per seed. In the
six derived formats, whole-number coordinates, bounds and minimum zoom are
encoded as floating-point values to match the declared fields. The original
JSON retains its number spelling. Both typed CBOR writers use RFC 8746 for numeric arrays in station-window,
coordinate lists, bounds and record profiles. Inputs retain ordinary arrays.

Both files are derived data. Sizes refer to the
checked-in compact UTF-8 input before key shuffling.

| Case | Bytes | Data and transformations |
|---|---:|---|
| [natural-earth](read/json/natural-earth/input.json) | 1,635,255 | Made with [Natural Earth 1:50m land, v5.1.2](https://raw.githubusercontent.com/nvkelso/natural-earth-vector/v5.1.2/geojson/ne_50m_land.geojson), [public domain](https://www.naturalearthdata.com/about/terms-of-use/). Retained 1,419 Polygon features with 60,636 coordinate pairs, omitted the MultiPolygon and re-encoded the collection as compact JSON. |
| [geonames](read/json/geonames/input.json) | 2,010,164 | Adapted from [GeoNames](https://www.geonames.org/), [cities15000.zip](https://download.geonames.org/export/dump/cities15000.zip), 2026-12-09, [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Selected 12,415 cities with population ≥ 50,000, kept eight columns, converted numeric fields and encoded the TSV records as JSON. The derived fixture retains CC BY 4.0. |

Run both read and write benchmarks from the repository root.

```sh
for format in json toml yaml msgpack cbor bson flexbuffers; do
  "build/bench/hosq_bench_$format" --benchmark_filter='^(natural-earth|geonames)/'
done
```

Setup caches all library downloads. To rebuild the fixtures, run
`python3 bench/support/workloads/real_json.py ne_50m_land.geojson cities15000.zip`.
The script checks both source SHA-256 hashes. GeoNames replaces its archive
regularly, so a later download requires an explicit snapshot update.

## Controlled profiles

The controlled profiles below keep the same seven record fields. See [JSON sparse-short](../json/sparse-short/main.cc) for a complete case.

| Case | Record data |
|---|---|
| mixed-types | Scalars and variable-length integer and floating-point arrays |
| sparse-short | Mostly empty arrays and short signed integers |
| long-mixed64 | Occasional long arrays and integers up to the signed 64-bit limits |
| escaped-text | File manifests encoded as JSON strings with tabs, newlines, quotes and Windows paths |
| long-ascii | 4 KiB access logs with square brackets around requests and spaces between entries |
| long-escaped | The same logs with quoted requests and newline separators |
| long-unicode | Approximately 4 KiB of complete multilingual library notices per string, in deterministic per-record order |

All three ASCII profiles use deterministic synthetic data. Removing all digits
still leaves 512 distinct names per profile.

- `long-escaped` uses the [Apache Common Log Format](https://httpd.apache.org/docs/2.4/logs.html#common)
  with [documentation IP addresses](https://www.rfc-editor.org/rfc/rfc5737).
  The generator resamples whole entries at the end of each block until exactly
  4,096 bytes fit. The 22,929 entries each have two quotes and a newline.
  These account for 3.28% of the decoded name bytes. In `long-ascii`, only
  those three delimiters per entry change. The decoded sizes are identical.
  JSON escaping adds 68,787 bytes to the wire size of `long-escaped`.
- `escaped-text` embeds one JSON file manifest per name. Across all manifests
  46,698 of 124,645 bytes (37.46%) require escaping in the outer JSON string.
  Varying path depths gives each manifest a distinct sequence of escapes.
  The fixture verifier parses each manifest and checks the paired logs.
  Timed readers process the outer document only. Binary formats store the
  same text directly.

## JSON references

[Browse the complete JSON documents](../reference/) in two layouts. Each pair
contains the same values and key order. Pretty uses two spaces per level.
Compact omits whitespace between tokens. Both end with a newline.

The 14 standard examples use the source order before shuffling.
The additional JSON DOM cases show irregular-tree seed 0 and the
[pinned Twitter document](../studies/json_dom/README.md). For geographic data, see
the [source credits and licenses](#large-json-documents) above. The GeoNames
copies retain CC BY 4.0. These files are for inspection only. The benchmark
never reads them. To refresh and verify them after generating the fixtures, run

```sh
python3 bench/tools/reference.py "$TWITTER"
python3 bench/tools/reference.py "$TWITTER" --check
```
