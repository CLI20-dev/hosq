# JSON comparison benchmarks

Each benchmark case builds a separate executable. The projection cases contain the HOSQ and Glaze schemas, yyjson implementation,
output verification, and Google Benchmark registration. The DOM and writer cases compare
HOSQ and yyjson directly.

| Source | Executable | Operation |
|---|---|---|
| `writer.cc` | `hosq_bench_writer` | Encode prebuilt records or an immutable yyjson DOM to a fresh JSON buffer |
| `record_order.cc` | `hosq_bench_record_order` | Compare typed views, owned DOM and yyjson on random and declaration-order keys |
| `typed_owned.cc` | `hosq_bench_typed_owned` | Decode owned `hosq::types::*` records vs yyjson materializing the same owned struct |
| `dom.cc` | `hosq_bench_dom` | Read and aggregate typed values, construct a DOM, and resolve JSON Pointers |
| `id_only.cc` | `hosq_bench_id_only` | Decode only the top-level `id` field |
| `partial_fields.cc` | `hosq_bench_partial_fields` | Decode five fields while ignoring two payload members |
| `partial_fields.cc` | `hosq_bench_partial_fields_randomize` | Decode the same five fields with independently shuffled object keys |
| `all_fields.cc` | `hosq_bench_all_fields` | Decode every declared field |
| `all_fields_randomize.cc` | `hosq_bench_all_fields_randomize` | Decode every field with independently shuffled object keys |
| `id_only_pretty.cc` | `hosq_bench_id_only_pretty` | ID-only projection from four-space-indented JSON |
| `partial_fields_pretty.cc` | `hosq_bench_partial_fields_pretty` | Partial projection from four-space-indented JSON |
| `all_fields_pretty.cc` | `hosq_bench_all_fields_pretty` | Complete projection from four-space-indented JSON |
| `all_fields_randomize_pretty.cc` | `hosq_bench_all_fields_randomize_pretty` | Complete projection with shuffled keys and four-space indentation |

The projection cases generate the same deterministic, pseudorandom 2,048-record JSON
array from the same fixed seed before timing. HOSQ and Glaze decode typed
records. yyjson builds its DOM and reads the same requested values directly.
Each projection executable verifies that all three implementations produce the same
checksum before Google Benchmark starts.

## Build

With Nix, you can build and run all comparison benchmarks directly:

```sh
nix run .#bench-json
nix run .#bench-json -- typed_owned dom writer
nix run .#bench-json -- all_fields -- --benchmark_repetitions=5 --benchmark_min_time=0.1s
nix run .#bench-json -- --list
```

Or build manually with yyjson 0.12.0 and Glaze 8.3.0:

```sh
cmake -S bench/comparison -B build/comparison -DCMAKE_BUILD_TYPE=Release \
  -DYYJSON_SOURCE=/path/to/yyjson/src/yyjson.c \
  -DGLAZE_SOURCE_DIR=/path/to/glaze-8.3.0
cmake --build build/comparison -j2
```

To build just the DOM benchmark, install Google Benchmark and configure with:

```sh
cmake -S bench/comparison -B build/dom -DCMAKE_BUILD_TYPE=Release \
  -DYYJSON_SOURCE=/path/to/yyjson/src/yyjson.c -DHOSQ_BENCH_DOM_ONLY=ON
cmake --build build/dom
build/dom/hosq_bench_dom --benchmark_repetitions=7 --benchmark_min_time=0.1s
```

The DOM benchmark uses the same compact input as the fixed-order projections.
Before timing it checks the value at every `/<row>/payload/count` pointer and
a missing pointer. It also checks every typed count and the final batch sum
against yyjson. To measure application work, run:

```sh
build/dom/hosq_bench_dom --benchmark_filter='^(process/sum_32|input_to_sum_32)/' \
  --benchmark_repetitions=5 --benchmark_min_time=0.10s
```

- `process/sum_32` takes a prebuilt DOM and the same 32 dispersed JSON Pointer
  strings, checks and reads each `payload.count` as a `uint64_t`, and sums the
  values modulo 2^64. DOM construction and destruction are outside the timer.
- `input_to_sum_32` starts from the input bytes and times through delivery of
  the same sum. The timer is paused during destruction after each iteration.

Both cases also include `yyjson_row_index`, an application-level variant that
builds a vector of root-array element pointers in one pass. It parses the row
ordinal from each query, indexes the vector and resolves the remaining pointer
with yyjson. It caches no field values. Index construction is timed in
`input_to_sum_32` and occurs during setup in `process/sum_32`.

Other cases isolate the costs of DOM construction and pointer resolution:

- `build` constructs and destroys a fresh DOM on every iteration.
- `lookup/first` and `lookup/last` test pointer existence on an already built
  DOM, repeatedly querying row 0 or row 2047 with the same pointer string.
- `lookup/dispersed_32` resolves all 32 dispersed pointers on a prebuilt DOM.
- `build_and_lookup_32` includes construction, 32 fixed-seed queries spread
  across the array, and destruction.

Input generation and pointer-string construction are outside the timed loops.
The HOSQ DOMs copy the input and validate it, including duplicate-key
detection. GenericDom indexes each container's direct children during
construction. DeferredDom follows subtree links and sparse array checkpoints
on a preorder tape and compares object names in the source on demand. yyjson
uses its default allocator and read flags 0, builds an immutable DOM, and
accepts duplicate object keys.

## Full DOM stress comparison

Use the [Twitter and record stress cases](../json_dom/weakness.md) to
compare owned HOSQ with JIT disabled and enabled, padded simdjson with a
reused parser, and yyjson. The standalone reader runs all three libraries
on the same input. Summarize the paired blocks with
`python3 bench/comparison/dom_weakness.py run1.csv run2.csv`.
These files come from `bench/json_dom/run.py`, separate from the Google
Benchmark pointer queries above.

## Measure writing

```sh
build/comparison/hosq_bench_writer --benchmark_repetitions=5 --benchmark_min_time=0.10s
```

The writer measures time from an in-memory representation to a complete compact
JSON buffer. Both HOSQ revisions use `Encoder::encode` on typed values and yyjson uses
`yyjson_write` with flags 0 on a prebuilt immutable DOM. Both results must
match the independent JSON fixture byte for byte before timing. Parsing and
input construction are outside the timer. Each iteration allocates a fresh
output. Buffers are released with timing paused in batches of 16.
The record fixtures contain one record, 2,048 records with ASCII names, or
2,048 records with escapes and multibyte UTF-8 in their names. An additional
2,048-record fixture uses a seeded generator to mix both name types. Each record has
an unsigned integer, a string, a binary64 number, and a boolean. Four further
fixtures isolate scalar output. `uint_array` contains 2,048 unsigned integers
of varying decimal widths. `whole_reals` and `decimal_reals` each contain
2,048 signed binary64 values, with integer values and six fractional decimal
digits respectively. `long_text` has an escaped newline followed by
16 KiB of ASCII and a multibyte UTF-8 suffix.

## Run projections

These are ordinary Google Benchmark executables:

```sh
build/comparison/hosq_bench_id_only \
  --benchmark_repetitions=5 --benchmark_min_time=0.1s
build/comparison/hosq_bench_partial_fields \
  --benchmark_repetitions=5 --benchmark_min_time=0.1s
build/comparison/hosq_bench_all_fields \
  --benchmark_repetitions=5 --benchmark_min_time=0.1s
build/comparison/hosq_bench_all_fields_randomize \
  --benchmark_repetitions=5 --benchmark_min_time=0.1s
```

Use `--benchmark_filter=HOSQ`, `Glaze`, or `yyjson` when process isolation is
required. Input generation and cross-library output verification happen before
timing. Timed work includes parsing, requested-value checksum calculation, and
destruction. HOSQ and Glaze also construct typed output; yyjson's DOM
construction and destruction are also timed.
Glaze receives a mutable string, so its normal temporary input padding and
restoration are included in the timed call.

The randomized-key cases use a second fixed-seed `std::mt19937_64` engine only
for member order and permute keys with `std::shuffle`. Their decoded values are
identical to the canonical-order cases.
Pretty inputs use a four-space indent at every nesting level and otherwise keep
the same values and ordering contract as their compact counterparts.

The id-only HOSQ schema skips the declared `payload` object. The partial-fields
schema skips `payload.none` and `payload.values`. Glaze skips unrequested keys
with `error_on_unknown_keys = false` and the default `validate_skipped = false`.
yyjson materializes the complete DOM.
It is an end-to-end application comparison, not a parser-only or conformance
claim.

## JSON record key order

Run `hosq_bench_record_order bench/read/json > record-order.csv` from the repo
root. This standalone comparison reports both layouts for `mixed-types` and
`sparse-short` separately, outside the standard aggregate. The checked-in
`random` inputs contain 512 records with 487 distinct key orders each.
`declared` uses the same records in HOSQ field declaration order. Before
timing, the benchmark checks equal byte counts, different layouts and equal
values after decoding and re-encoding. It interleaves both layouts and all
three readers in each block, with one warm-up and 21 measured blocks of 32
fresh reads. Times include input ownership and result destruction. Typed
fields use Document-backed string views and spans.

To build just this comparison with Clang and yyjson 0.12.0, set `YYJSON_SRC`
to its `src` directory and run from the repo root.

```sh
build=$(mktemp -d)
clang -O3 -DNDEBUG -mcpu=native -c "$YYJSON_SRC/yyjson.c" -o "$build/yyjson.o"
clang++ -std=c++23 -O3 -DNDEBUG -mcpu=native -DHOSQ_ENABLE_JSON_DOM_JIT=1 \
  -Iinclude -I"$YYJSON_SRC" bench/comparison/record_order.cc "$build/yyjson.o" \
  -o "$build/hosq_bench_record_order"
"$build/hosq_bench_record_order" bench/read/json > record-order.csv
```
