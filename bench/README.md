# Read and write benchmarks

Start with a format and a workload. For example, open
[json/service-config/main.cc](json/service-config/main.cc) to inspect the
read and write loops, or run it from the case directory.

[JSON](json/) · [BSON](bson/) · [CBOR](cbor/) · [MessagePack](msgpack/) · [FlexBuffers](flexbuffers/) · [TOML](toml/) · [YAML](yaml/)

## Run one case

From the repository root, with Nix and Make installed:

```sh
cd bench/json/service-config
make
./main
```

Make creates `service-config.json` next to `main.cc`. Edit the file and
run `./main` again. Keep the schema unchanged. Local inputs are ignored by
Git and survive rebuilds. Move the file aside and run `make` to restore it.

| To do this | Open |
|---|---|
| Browse example inputs without building | [reference/](reference/) |
| Measure field selection, DOM lookup, reuse or compilation | [studies/](studies/) |
| Change input generators, library adapters or build rules | [support/](support/) |
| Collect measurements or publish the HTML report | [tools/](tools/) |

<details>
<summary>Build cache, key order and benchmark filters</summary>

The first build prepares dependencies and verifies the 98 inputs in
`build/bench/read`. Subsequent builds reuse the cache. Run `nix develop .#bench`
from the root to enter the build environment once. `make clean` removes only
the executable link. The full suite runs the same case code with the verified
inputs. It ignores local edits.

Leave `HOSQ_BENCH_SEED` unset to time the exact input bytes. Set it to
shuffle keys before timing.

```sh
./main --benchmark_list_tests
HOSQ_BENCH_SEED=0 ./main --benchmark_filter='/read-fresh/'
./main --benchmark_filter='/write-fresh/'
```

</details>

## Published results

Running a case leaves the documentation unchanged. The optional
[publisher](tools/publish_docs.py) embeds measurements into [HTML templates](tools/templates/)
for the documentation site.

| To compare | Start here |
|---|---|
| Seven formats, fresh documents and output buffers | [Interactive overview](../docs/benchmarks/index.html) · [Median times in µs](../docs/benchmarks/data/summary.csv) |
| JSON DOM input preparation | [Fresh, reused and prepared](../docs/benchmarks/index.html#lifecycle) · [Elapsed times](../docs/benchmarks/data/json-lifecycle-2026-12-14.csv.gz) |
| JSON DOM against yyjson and simdjson | [Full-document comparison](studies/json_dom/README.md) |
| Fresh versus reused documents | [Document benchmarks](studies/document/README.md) |
| Revisions with compatible APIs | [Local comparison](studies/performance/README.md) |

The [Document benchmarks](studies/document/) measure fresh and reused DOMs over
all seven formats and isolate key and value order on three binary formats.
HOSQ typed reads copy the input into a fresh document and decode text
and sequences as `String` (string view) and `Array` (read-only span).
Glaze reads the same bytes into records with strings and vectors. Both
results are destroyed inside the read timer. During writes the prepared
document stays alive until encoding finishes.

## JSON references

[Browse the complete JSON documents](reference/) in two layouts. Each pair
contains the same values and key order. Pretty uses two spaces per level.
Compact omits whitespace between tokens. Both end with a newline.

The 14 standard examples use the source order before shuffling.
The additional JSON DOM cases show irregular-tree seed 0 and the
[pinned Twitter document](studies/json_dom/README.md). For geographic data, see
the [source credits and licenses](#large-json-documents) below. The GeoNames
copies retain CC BY 4.0. These files are for inspection only. The benchmark
never reads them. To refresh and verify them after generating the fixtures, run

```sh
python3 bench/tools/reference.py "$TWITTER"
python3 bench/tools/reference.py "$TWITTER" --check
```

## Document workloads

The primary suite compares five deterministic schemas and two geographic datasets in all seven formats.
The [schema headers](support/workloads/) define each Glaze model and its HOSQ fields.
The build prepares a shared fixture for each document and format. See [benchmark inputs](#benchmark-inputs).

| Document | Shape and scale |
|---|---|
| service-config | One small configuration with a nested listener, retry policy and origin strings |
| station-window | A station identifier and timestamp with three columns of 2,048 floating-point or integer values |
| order-ledger | 128 orders with a variable number of nested line items and integer currency amounts |
| translation-map | Locale metadata and 64 dynamic message keys mapped to Japanese strings |
| route-network | Two collections containing 96 stops and 24 routes connected by stop codes |

## JSON DOM benchmark priorities

Use these priorities to guide performance investigations. They reflect how
closely the inputs represent complete documents. Production traffic may
justify a different order.

| Priority | Inputs | What to check |
|---|---|---|
| P0 | Five primary documents above, Natural Earth and GeoNames | Compare fresh DOM reads and writes separately. Inspect regressions in each document, including small inputs. |
| P1 | Seven controlled profiles below, compact variants of primary documents | Isolate costs such as UTF-8 validation, escaping, number parsing and whitespace handling. |
| P2 | Synthetic JIT experiments such as 8,000 rows with rotating keys, constant columns or uniform code arrays | Test a specific optimization and its fallback. Raise the priority when a representative workload shows the same pattern. |

For a JSON DOM comparison with yyjson, show the seven P0 documents first.
Also report the complete 14 standard cases and the JSON DOM read mean
with [irregular-tree](studies/json_dom/README.md#matrix-comparison) as case 15. Keep derived variants and
synthetic experiments separate to avoid counting a document multiple times.
For the tree, use the geometric mean of the seven seed-specific ratios.
Divide median yyjson time by median HOSQ time, so a ratio above
one favors HOSQ. Use the unweighted geometric mean of these ratios within
each group and identify whether the JIT was enabled.

### JSON number diagnostics

The [number benchmarks](json/diagnostics/) measure decimal conversion alone
and parsing a complete numeric array. They run separately from the 14 cases.

```sh
cmake --build build/bench --target number_parse number_array
./build/bench/number_parse
./build/bench/number_array
```

### JSON write buffer placement

Keep the fresh-output timings above as the API comparison. To check how much
the allocator's choice of address affects the result, build the optional
`json_write_layout` target in the configured benchmark build directory.

```sh
cmake --build build/bench --target json_write_layout
build/bench/json_write_layout > layout.csv
```

The diagnostic prepares ordinary owning DOMs for `long-unicode` and
`long-ascii`. HOSQ appends to a reserved string and yyjson uses a pool in
the same storage. Both start writing at the same byte for each offset from
a 16 KiB boundary. The input arenas and node layouts remain library-specific.
The runner checks each output against that writer's fresh output outside
timing. Each of four rounds reverses the previous traversal and writer order.

Compare the median CPU time per write across all 32 samples per document
and writer. Also inspect the median at each of the eight offsets to spot
placement sensitivity. Keep these results separate from fresh writes.

### Short stop codes

For a diagnostic of string arrays, concatenate each route's `stops` array
from [route-network](support/workloads/fixtures.py) in input order.
Keep duplicates. The 24 routes contain 204 references to 96 stops, starting
with `["S000","S003","S006","S007","S010","S013","S016"]`. Two-space
indentation and a trailing newline give 2,043 input bytes. A compact write
from a prepared DOM produces 1,429 bytes. Time a fresh output buffer and
its destruction. Also measure the full document because the original
arrays contain only 3 to 14 codes each.

## Large JSON documents

All seven formats share these two JSON sources. Every adapter receives the same
values, and all readers in a format receive the same bytes per seed. In the
six derived formats, whole-number coordinates, bounds and minimum zoom are
encoded as floating-point values to match the declared fields. The original
JSON retains its number spelling. As for station-window, the Glaze CBOR
write model emits ordinary arrays for bounds and coordinates.

An additional JSON read measurement, [yyjson-typed](support/workloads/yyjson_typed.hh),
parses a fresh yyjson document, copies all fields into the same owning C++ model
as Glaze typed and releases both objects. The original yyjson series measures
the immutable DOM. Both files are derived data. Sizes refer to the
checked-in compact UTF-8 input before key shuffling.

| Case | Bytes | Data and transformations |
|---|---:|---|
| [natural-earth](support/read/json/natural-earth/input.json) | 1,635,255 | Made with [Natural Earth 1:50m land, v5.1.2](https://raw.githubusercontent.com/nvkelso/natural-earth-vector/v5.1.2/geojson/ne_50m_land.geojson), [public domain](https://www.naturalearthdata.com/about/terms-of-use/). Retained 1,419 Polygon features with 60,636 coordinate pairs, omitted the MultiPolygon and re-encoded the collection as compact JSON. |
| [geonames](support/read/json/geonames/input.json) | 2,010,164 | Adapted from [GeoNames](https://www.geonames.org/), [cities15000.zip](https://download.geonames.org/export/dump/cities15000.zip), 2026-12-09, [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Selected 12,415 cities with population ≥ 50,000, kept eight columns, converted numeric fields and encoded the TSV records as JSON. The derived fixture retains CC BY 4.0. |

Run both read and write benchmarks from the repository root.

```sh
for format in json toml yaml msgpack cbor bson flexbuffers; do
  nix run .#bench-formats -- "$format" -- --benchmark_filter='^(natural-earth|geonames)/'
done
```

No download is needed to run the benchmarks. To rebuild the fixtures, run
`python3 bench/support/workloads/real_json.py ne_50m_land.geojson cities15000.zip`.
The script checks both source SHA-256 hashes. GeoNames replaces its archive
regularly, so a later download requires an explicit snapshot update.

## Controlled profiles

The controlled profiles below keep the same seven record fields. See [JSON sparse-short](json/sparse-short/main.cc) for a complete case.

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

For each case and seed, all readers receive identical wire bytes. The common
series are HOSQ typed, HOSQ DOM, Glaze typed, Glaze generic and the native
reference adapter. JSON also includes yyjson 0.12.0, which reads an immutable
DOM and writes from a prepared DOM. The format benchmark compiles both the
C++ adapters and `yyjson.c` with `-O3 -DNDEBUG`. Plain CMake builds take the
source via `-DYYJSON_SOURCE=/path/to/yyjson/src/yyjson.c`. Nix supplies the
pinned source. The native JSON, TOML, YAML, MessagePack and CBOR readers
parse a fresh document tree on each iteration. The BSON and FlexBuffers
readers validate the bytes and return a view into the input. Their timings
include validation. Conversion to records for comparison happens before timing.
Glaze uses `glz::generic_u64` to preserve 64-bit integers.
Glaze 9.1.0 lacks direct generic BSON I/O and a FlexBuffers codec. These
entries appear as N/A. CBOR uses ordinary arrays for all adapters.

The typed comparison checks UTF-8 in both JSON readers. For TOML, YAML,
MessagePack, CBOR and BSON it uses `hosq-trusted` with
`ReaderOptions{.check_utf8 = false}` and the standard Glaze reader on valid text.
The default HOSQ reader is timed separately for validation cost
measurements. The policy is fixed per format before timing and never selects
the faster result per workload.

For DOM reads the matrix selects the UTF-8 policy per peer. yyjson and
toml++ reject malformed text. rapidyaml, msgpack-cxx, libcbor and FlatBuffers
accept our malformed text probes, so those columns use `hosq-dom-trusted`.
Glaze generic follows Glaze typed, including trusted TOML. libbson 1.30.3
rejects invalid keys but accepts invalid nested strings. The BSON read column
uses `libbson-utf8`, which also walks string values with `bson_utf8_validate`.
Workload pages include the original libbson time. libbson and FlatBuffers
return borrowed views while HOSQ builds an owned DOM.

The [DOM probes](../docs/benchmarks/data/dom-utf8-probes.csv) record
0 for rejection and 1 for acceptance. Each zero-based offset identifies the
byte replaced with `0xff` in a name or dictionary key. Offset −1 is the intact
input. The native and matched columns differ only for BSON.

For Glaze writes, both the typed and generic comparisons select the trusted
HOSQ writer. [Writer probes](../docs/benchmarks/data/writer-utf8-probes.csv)
test 5- and 4,096-byte keys and values with and without a malformed byte.
Glaze 9.1.0 preserved that byte in all 264 invalid cases, including strings
containing a quote. Benchmarks use
valid text only. The standard HOSQ writer is also measured for all formats.
The DOM fast paths can reuse previously validated text. [Profile writer probes](../docs/benchmarks/data/library-write-probes.csv)
also support trusted HOSQ output against rapidyaml, msgpack-cxx, libcbor,
libbson and FlatBuffers for the tested string values. The yyjson and toml++
comparisons retain default timings with a validation mismatch label.

[Encoding probes](../docs/benchmarks/data/utf8-probes.csv) record Glaze 9.1.0
and HOSQ behavior separately from timing. For each shuffled seed (0–6), we
replaced the first, middle or last byte of the first record's name in
`long-unicode` and the lexicographically first message key in `translation-map`
with `0xff`. The fingerprint identifies the original bytes. Both default
readers rejected these mutations in JSON. Only HOSQ rejected them in the
other five formats. This aligns UTF-8 work for the tested text paths without
implying identical semantics on all inputs. HOSQ copies input into its
document and Glaze reads directly. The translation dictionary uses
`MappingValue` in HOSQ and `std::map` in Glaze.

A write starts from prepared typed records or an already parsed dynamic
document and creates a fresh output buffer. The reference implementation
decodes writer output outside timing to verify all record values.
With no seed, the runner reads the verified `input.<format>` byte for byte.
With `HOSQ_BENCH_SEED`, the seven document workloads recursively shuffle
object keys in the canonical JSON and encode one shared wire input before
timing. The seven controlled profiles shuffle keys within each record. Values and array order are identical across seeds. Typed writers emit
their schema order. Some formats also order keys during serialization.

```sh
nix run .#bench-formats -- json -- --benchmark_filter='^mixed-types/read-fresh/'
nix run .#bench-report -- /tmp/hosq-report --seeds 32 --repetitions 5
```

From a configured benchmark build, a controlled profile can also be run independently.

```sh
cmake --build build/bench --target json_sparse_short
./build/bench/json_sparse_short
```

The five document shapes are generated by [workloads/fixtures.py](support/workloads/fixtures.py).
Their JSON fixtures hold the expected values independently of all timed parsers.
Reads compare every decoded value with that document before timing. Write output
is decoded by the format-specific reference and compared with the same document.
The benchmark uses block-style YAML for the seven document inputs. Native writers start
with their parsed native model; libbson and FlatBuffers traverse their views
to build fresh wire output. On the controlled profiles the format-specific
writers start from typed records, except yyjson, which starts from its DOM.
The seven controlled input profiles are defined in [cases/](support/cases/).
## Benchmark inputs

CMake and the Nix format runners prepare the data before the benchmark starts.
Only GeoNames and Natural Earth need checked-in input files. The two C++ generators
and Python build 84 synthetic inputs and 12 geographic conversions. All 98 files must match [inputs.sha256](support/inputs.sha256).
The manifest also detects a change in the writer or standard library shuffle order.
Use the pinned Nix build to reproduce the original byte order.

For the standalone benchmarks and the documentation publisher, run from the
repository root. Keep the output link while comparing revisions.

```sh
mkdir -p build
nix build .#bench-inputs --out-link build/bench-inputs
export HOSQ_BENCH_READ_DIR="$PWD/build/bench-inputs"
python3 bench/support/workloads/fixtures.py "$HOSQ_BENCH_READ_DIR"
```

Alternatively, with a configured CMake benchmark build, run
`cmake --build build --target bench_inputs`. This writes to `build/read`,
the default directory for the standalone tools. To share existing inputs
between CMake builds, configure with `-DHOSQ_BENCH_READ_DIR=/absolute/path`.
That directory is read only and supplied by the caller. Run the verification
command above on it before comparing revisions. Review any intentional changes
to the generated bytes before updating the manifest.

The report retains the raw samples by format and seed, writes `summary.csv`,
and produces one histogram per case and operation. Each histogram observation
is the median CPU time in µs/document for a distinct wire input. Raw reports
contain wire fingerprints for identifying identical inputs across seeds.
Set `HOSQ_BENCH_SEED` to replay a seed with an individual executable.

The format matrix uses re-encoded inputs. For JSON this changes both key
order and whitespace. The report also runs a separate seven-document
JSON DOM comparison against yyjson with the same executable. It alternates
the original file (seed unset) and the compact shuffle (seed set, including
zero) in successive rounds, with both readers timed on identical bytes.
See `raw/json-inputs/` and the published `data/json-inputs.csv`. These
measurements stay out of the format aggregates.

The separate JSON lifecycle table is a dated experiment. Publishing the
suite reads its archived samples without mixing them into the CPU-time
matrix. The CSV identifies the two HOSQ revisions, the order in which their
object files were linked, the input layout, shuffle seed and round. Group
by case, mode and reader, then take the median of `elapsed_us` for rows with
`input=shuffle`. Original files and compact files in original key order are
included as controls.

The [compile-time workload](studies/compile_time/README.md) measures compiler costs.
The [local performance runner](studies/performance/README.md) uses its pinned
JSON workloads for manual revision comparisons.

To refresh the [benchmark pages](../docs/benchmarks/index.html), run
`bench/tools/publish_docs.py` with the report directory, measurement platform and
the minimum time used for that run. Use Python with Matplotlib installed.
The report reads the case list from `inputs.sha256`. The publisher needs
the generated inputs for the document examples.

```sh
nix run .#bench-report -- ./build/bench-report --seeds 7 --repetitions 3 --min-time=0.005s
nix build .#bench-inputs --out-link ./build/bench-inputs
export HOSQ_BENCH_READ_DIR="$PWD/build/bench-inputs"
python3 bench/tools/publish_docs.py ./build/bench-report --platform "macOS arm64" --min-time=0.005s
```

For the ARM64 and x86-64 switch, generate one complete report per host
and follow [two-platform publication](studies/json_dom/README.md#two-platform-publication).
The selected architecture applies to both operations and all workload pages.
