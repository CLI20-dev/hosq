# Read and write benchmarks

Each directory under `read/<format>/<case>/` is a separately buildable benchmark.
For example, [JSON sparse-short](read/json/sparse-short/) contains the wire
input, the HOSQ and Glaze schemas and read calls, the nlohmann-json reader,
and a `main.cc` registering the five series. The format executable runs the
same registrations and adds the writers from `write/<format>/`.

| Case | Record data |
|---|---|
| mixed-types | Scalars and variable-length integer and floating-point arrays |
| sparse-short | Mostly empty arrays and short signed integers |
| long-mixed64 | Occasional long arrays and integers up to the signed 64-bit limits |
| escaped-text | Short strings containing Unicode, quotes and backslashes |
| long-ascii | 4 KiB ASCII strings |
| long-escaped | The same ASCII strings with an escape every 77 bytes |
| long-unicode | 4 KiB UTF-8 strings containing repeated `観!` |

For each case and seed, all readers receive identical wire bytes. The five
series are HOSQ typed, HOSQ DOM, Glaze typed, Glaze generic and the native
reference adapter. The native JSON, TOML, YAML, MessagePack and CBOR readers
parse a fresh document tree on each iteration. The BSON and FlexBuffers
readers validate the bytes and return a view into the input. Their timings
include validation. Conversion to records for comparison happens before timing.
Glaze uses `glz::generic_u64` to preserve 64-bit integers.
Glaze 9.1.0 lacks direct generic BSON I/O and a FlexBuffers codec. These
entries appear as N/A. CBOR uses ordinary arrays for all adapters.

A write starts from prepared typed records or an already parsed dynamic
document and creates a fresh output buffer. The reference implementation
decodes writer output outside timing to verify all record values.
With no seed, the runner reads the checked-in `input.<format>` byte for byte.
With `HOSQ_BENCH_SEED`, it loads the same fixture, shuffles each record's
members independently and encodes one shared input before timing. Values and array order are identical across seeds. Typed writers emit
their schema order. Some formats also order keys during serialization.

```sh
nix run .#bench-formats -- json -- --benchmark_filter='^mixed-types/read-fresh/'
nix run .#bench-report -- /tmp/hosq-report --seeds 32 --repetitions 5
```

From a configured benchmark build, run one case without building the other cases.

```sh
cmake --build build --target read_json_sparse_short
./build/read_json_sparse_short
```

The fixed inputs can be regenerated from the seven profiles in [cases/](cases/).
Run these commands from the repository root with the benchmark build in `build/`.

```sh
cmake --build build --target generate_inputs
./build/generate_inputs bench/read
```

The report retains the raw samples by format and seed, writes `summary.csv`,
and produces one histogram per case and operation. Each histogram observation
is the median CPU time in µs/document for a distinct wire input. Raw reports
contain wire fingerprints for identifying identical inputs across seeds.
Set `HOSQ_BENCH_SEED` to replay a seed with an individual executable.

The [compile-time workload](compile_time/README.md) measures compiler costs.
The existing [PR performance workflow](performance/README.md) uses its pinned
JSON workloads for revision comparisons.
