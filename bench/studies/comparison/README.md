# JSON comparisons

These studies measure how much of a record an application reads. They share
a [2,048-record input](projection_input.hh) and [HOSQ projections](projection.hh)
with the [revision comparison](../performance/README.md).

| Case | What the application consumes |
|---|---|
| [id_only](id_only.cc) | Top-level ID |
| [partial_fields](partial_fields.cc) | ID and four payload fields |
| [all_fields](all_fields.cc) | Every field, including the four-element array |
| [typed_views](typed_views.cc) | The same typed views backed by HOSQ or yyjson storage |
| [dom](../../dom/) | JSON Pointer lookup and aggregation |
| [writer](writer.cc) | Byte-exact output from prepared records, arrays and strings |

Projection names accept `_pretty` for four-space indentation. The partial
and full projections also have `_shuffled` variants. Use
`all_fields_shuffled_pretty` to combine both. The executable prefix is
`hosq_bench_`. Glaze is pinned to 9.1.0 throughout the current suite.

The projection cases generate the same deterministic, pseudorandom 2,048-record JSON
array from the same fixed seed before timing. HOSQ and Glaze decode typed
records. yyjson builds its DOM and reads the same requested values directly.
Each projection executable verifies that all three implementations produce the same
checksum before Google Benchmark starts.

## Build

Run setup once from the repository root. Build all twelve executables or
select one target with `--target hosq_bench_id_only`.

```sh
./bench/setup.sh
./bench/setup.sh -- cmake -S bench/studies/comparison -B build/comparison -G Ninja -DCMAKE_BUILD_TYPE=Release
./bench/setup.sh -- cmake --build build/comparison
build/comparison/hosq_bench_all_fields --benchmark_repetitions=5 --benchmark_min_time=0.1s
```

## Full DOM stress comparison

Use the [Twitter and record stress cases](../json_dom/weakness.md) to
compare owned HOSQ with JIT disabled and enabled, padded simdjson with a
reused parser, and yyjson. The standalone reader runs all three libraries
on the same input. Summarize the paired blocks with
`python3 bench/studies/comparison/dom_weakness.py run1.csv run2.csv`.
These files come from `bench/studies/json_dom/run.py`, separate from the Google
Benchmark [pointer queries](../../dom/).

## Measure writing

```sh
build/comparison/hosq_bench_writer --benchmark_repetitions=5 --benchmark_min_time=0.10s
```

The writer measures time from an in-memory representation to a complete compact
JSON buffer. Both HOSQ revisions use `hosq::dump` on typed values and yyjson uses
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
build/comparison/hosq_bench_all_fields_shuffled \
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
