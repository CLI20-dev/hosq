# Full JSON DOM reads on macOS

[Prepare the benchmark inputs](../../README.md#benchmark-inputs) before running these commands.

This standalone benchmark adds the original 631,515-byte
[simdjson twitter.json](https://raw.githubusercontent.com/simdjson/simdjson/d809a72c15b21f1bea31da08134e5c7f66abf836/jsonexamples/twitter.json).
The runner requires SHA-256
`30721e496a8d73cfc50658923c34eb2c0fbe15ee6835005e43ee624d8dedf200`.
Twitter and its controls are excluded from the workload averages.

The runner also includes [ten DOM stress cases](weakness.md) in a
separate CSV group. Use `--weakness-only` for those cases and three
references. The archived raw CSV and tables below predate this addition.

## Matrix comparison

The main format page uses [fresh.cc](fresh.cc) and [fresh.py](fresh.py) for
its two JSON DOM read columns. The 14 generated inputs must match the
format run at each seed. The publisher checks sizes and wire fingerprints
and computes the median per distinct input, then the median over inputs.
The matrix and standalone runner also report a 15-case JSON DOM read mean
covering the standard 14 and one synthetic tree workload. P0 and the
standard 14 keep their original scope.

- Twitter stays separate. All 21 samples use the pinned bytes including whitespace.
- Run `python3 bench/studies/json_dom/irregular_tree.py --seed 0 > irregular-tree.json`
  with seeds 0–6. Branches vary in depth and width, with empty containers,
  recurring and generated keys, plain ASCII strings, both booleans,
  nulls, integers above 2⁵³ and fractional and exponent forms. The seven
  inputs reach 16 levels and range from 100,631 to 209,367 bytes.
  Keys and string values use printable ASCII without escapes. This preserves
  the original tree shapes, scalar types and encoded token lengths at each seed.
  Use `escaped-text` and `long-unicode` to study string handling separately.
- For each tree seed compare identical bytes. The publisher checks each
  SHA-256 against the generator. Take the geometric mean of the per-seed
  median times for this row only. Dividing these means gives the geometric
  mean of the seven paired ratios. Each tree has equal weight regardless
  of size. Individual times and hashes are in the fresh and reuse CSVs.
- The fresh comparison includes parser construction, parsing and destruction.
  No caller padding is assumed. simdjson DOM uses `parse_unpadded` in the
  matrix and `parse(data, size, true)` in a separate column. HOSQ copies
  into a Document, yyjson uses flags zero. All readers validate UTF-8.
- The separate reuse run compares HOSQ reset, assign and parse with a
  reusable simdjson DOM parser including input copy. A prepared padded
  string is timed separately with a reusable simdjson parser. Storage is
  warmed before timing. These controls do not enter the matrix.
- Serialized DOMs are checked against the input outside the timed loop,
  including member order and decoded values. No later application access
  is timed. HOSQ can defer materialization.

Run from the repository root with the same compiler, standard library,
optimization flags, generated inputs and seed count as the format run.
Set `REPORT` to the output directory from `bench/tools/report.py`, `SIMD` to the
simdjson 5.0.2 singleheader directory, `YY` to yyjson 0.12.0's src directory,
`TWITTER` to the pinned file, `BM` to the Google Benchmark 1.9.4 prefix,
and `NJ` to the nlohmann/json 3.12.0 include directory.

```sh
W=$(mktemp -d)
export HOSQ_BENCH_READ_DIR=${HOSQ_BENCH_READ_DIR:-"$PWD/build/read"}
clang -O3 -DNDEBUG -c "$YY/yyjson.c" -o "$W/yy.o"
clang++ -std=c++23 -O3 -DNDEBUG -c "$SIMD/simdjson.cpp" -o "$W/simd.o"
clang++ -std=c++23 -O3 -DNDEBUG -DHOSQ_ENABLE_JSON_DOM_JIT=0 \
  -DHOSQ_BENCH_READ_DIR=\"$HOSQ_BENCH_READ_DIR\" \
  -Iinclude -Ibench/support -I"$BM/include" -I"$NJ" -I"$SIMD" -I"$YY" \
  bench/studies/json_dom/fresh.cc "$W/simd.o" "$W/yy.o" "$BM/lib/libbenchmark.a" \
  -pthread -o "$W/fresh"
python3 bench/studies/json_dom/fresh.py "$W/fresh" "$TWITTER" "$REPORT/json-fresh.csv"
python3 bench/studies/json_dom/fresh.py "$W/fresh" "$TWITTER" "$REPORT/json-reuse.csv" --reuse
python3 bench/tools/publish_docs.py "$REPORT" --platform "your platform and compiler" --min-time=0.005s
```

The defaults use seven seeds and three repetitions with random interleaving.
Pass `--seeds`, `--repetitions` and `--min-time` to both runs for other settings.
The published Apple M3 Max build used Nix Clang 21.1.8 and
`-mmacosx-version-min=26.0` throughout. The publisher also accepts a
format report without either supplemental CSV and then omits this study.

### Two-platform publication

Run the [full format suite](../../README.md) on both machines, with seven
seeds, three repetitions and a 0.005s minimum. Add the two JSON DOM CSVs
above to **each** report directory. For the Linux standalone JSON reader,
use `-march=x86-64` throughout and link Google Benchmark 1.9.4 with the
same C++ standard library as the harness. The December 15 run used libc++
and simdjson selected Haswell on Linux and arm64 on macOS.

Publish the two reports together from the primary checkout. Set
`HOSQ_BENCH_READ_DIR` to the generated fixtures before running the publisher.

```sh
python3 bench/tools/publish_docs.py "$REPORT" --min-time=0.005s \
  --platform 'Apple M3 Max · macOS 27.2.1 · Nix Clang 21.1.8 · C++23 -O3' \
  --x86-report "$X86_REPORT" \
  --x86-platform 'Intel Core i9-9880H · Linux · Nix Clang 21.1.8 · C++23 -O3'
```

The publisher checks the wire fingerprints, sizes and repetition counts
across both suites and matches SHA-256 digests for JSON DOM inputs.
The platform links switch between independent reports. The archived
Apple M3 Max experiments and adapter probes remain separate from the
selected machine’s suite measurements.

## Archived comparison from the repository root

The measured tree was local dev bb92ffc with existing working changes.
The Mac ran macOS 27.2.1 arm64. Nix Clang 23.1.5 selected apple-m3 for
`-mcpu=native`. The supplied directory contains simdjson 5.0.2 single-header
sources and yyjson **0.5.1** (the regular CMake benchmark specifies 0.12.0).
Both objects are rebuilt to use the same compiler and optimization settings.

```sh
export PATH=/nix/store/g60d1lw3cp3js1sly6ns7b45wps9sar4-clang-wrapper-23.1.5/bin:/nix/store/3j0hvszcqcb2vwm5dz0xxfb06cx49k86-python3-3.14.10/bin:$PATH
D=${TMPDIR%/}/yyjson-twitter.8dLvgK
W=$(mktemp -d)
clang -O3 -DNDEBUG -mcpu=native -c "$D/yyjson.c" -o "$W/yyjson.o"
clang++ -std=c++23 -O3 -DNDEBUG -mcpu=native -c "$D/simdjson.cpp" -o "$W/simdjson.o"
clang++ -std=c++23 -O3 -DNDEBUG -mcpu=native -DHOSQ_ENABLE_JSON_DOM_JIT=1 \
  -Iinclude -iquote "$D" bench/studies/json_dom/compare.cc "$W/simdjson.o" "$W/yyjson.o" -o "$W/compare"
python3 bench/studies/json_dom/run.py "$W/compare" "$D/twitter.json" > "$W/raw.csv"
```

## Measurement

Each document runs in a separate process. Each variant builds the entire
DOM and checks for parse errors. A compiler barrier keeps the result live.
The timed loop includes destruction of fresh documents and parsers.
File I/O, input preparation, DOM serialization and verification are outside
the timer. Before warmup, each variant serializes its DOM. Python compares
every result to the same input recursively, rejecting duplicate keys,
preserving array order and distinguishing booleans from numbers. Object
order and numeric spelling are ignored. No fields are selected or visited
during timing. Deferred string decoding on access is excluded.

- HOSQ runs fresh and reused DOMs separately. Owned reads copy the input
  from a string view. The separate borrowed runs now supply an extra 64 writable bytes.
  HOSQ fills the suffix during timing. Earlier borrowed results used unpadded input. Borrowed inputs are restored after verification
  and checked after timing. The two `hosq_jit_*` variants permit native
  specialization. Thread-local code pages may survive warmup.
- `hosq_reuse_owned`, `hosq_reuse_borrow` and `hosq_jit_reuse_owned` each
  keep a separate DOM. Warmup establishes capacity. Each timed iteration
  calls `reset()`, prepares the input and parses the full input. The final destruction is
  outside timing. Compare owned reads with `simd_reuse_copy` when both
  parsers should copy the input during timing.
- simdjson uses preallocated padding (`*_pad`), `parse_unpadded`
  (`*_unpad`), or `parse(data, size, true)` (`*_copy`). The latter copies
  into the parser's padded buffer. The reused parser retains capacity
  across calls in all three modes.
- yyjson uses `yyjson_read` with flags zero and frees each document.
  No in-situ mode, pool or caller padding is used.

Each [raw CSV](raw.csv) row gives elapsed steady-clock microseconds per
document averaged over one block. The loop count is 24,000,000 divided by
input bytes, rounded down and clamped to 24–4,000. Warmup takes half that
many iterations. We shuffle variant order in each of 15 blocks with
MT19937 seed 504 and take the median of the 15 block averages.

## Reusing a DOM

```cpp
hosq::Document<> dom;
for (std::string_view input : inputs) {
  dom.reset();
  dom.assign(input);
  if (auto error = hosq::parse<hosq::json::Reader<>>(dom))
    return error;
  consume(dom->view());
}
```

`reset()` discards the root and ends any input borrow. All previous handles
and views become invalid. A parse failure also empties the document.
`dom->clear()` keeps the root container. Storage can grow on demand
and some reader paths may still allocate.

## Mac results (archived before the reuse variants)

The 7 and 14 columns are unweighted geometric means of the per-document
ratio of yyjson median time to variant median time. Above 1 favors the
variant. The remaining columns are individual medians in µs/document.

| Variant | Standard 7 | All 14 | Twitter | Compact | ASCII |
|---|---:|---:|---:|---:|---:|
| `hosq_owned` | 1.148 | 1.283 | 243.04 | 195.84 | 176.62 |
| `hosq_jit_owned` | 1.160 | 1.291 | 242.49 | 196.16 | 177.11 |
| `hosq_borrow` | 1.134 | 1.328 | 254.75 | 207.34 | 188.33 |
| `simd_fresh_pad` | 0.791 | 0.836 | 143.66 | 132.90 | 124.96 |
| `simd_reuse_pad` | 0.916 | 0.901 | 144.18 | 132.22 | 124.30 |
| `simd_fresh_unpad` | 0.721 | 0.777 | 160.51 | 148.15 | 140.08 |
| `simd_reuse_unpad` | 0.826 | 0.833 | 160.74 | 148.93 | 139.77 |
| `yyjson` | 1.000 | 1.000 | 142.00 | 119.04 | 121.68 |

Standard document medians in µs/document with fresh allocations.

| Document | HOSQ owned, off | HOSQ owned, on | simdjson padded | yyjson |
|---|---:|---:|---:|---:|
| service-config | 0.162 | 0.163 | 0.263 | 0.193 |
| station-window | 20.766 | 20.548 | 32.664 | 23.900 |
| order-ledger | 15.662 | 15.609 | 20.466 | 18.368 |
| translation-map | 0.517 | 0.518 | 0.807 | 0.600 |
| route-network | 4.137 | 4.131 | 5.028 | 4.801 |
| natural-earth | 817.611 | 832.783 | 1277.535 | 855.752 |
| geonames | 697.927 | 638.861 | 955.325 | 806.439 |

### Twitter diagnostics

Removing only whitespace outside strings leaves 466,906 bytes. The ASCII
control replaces each of 95,406 non-ASCII bytes with an ASCII x. It changes
string values and keeps byte lengths and structure. Each control is checked
against its own input. The HOSQ owned (off) gap to yyjson falls from 101.04
to 76.80 to 54.95 µs. These differences include changes to input size or
content and parser path selection.

In a separate untimed build with counters in temporary header copies,
all three inputs gave the same counts with JIT allowed.

- At the successful node size update the DOM contained 27,259 nodes of
  16 bytes each (436,144 bytes of live slots). This includes key nodes.
- In the general reader's `parse_key`, 5,064 keys took the small filter
  branch, with 173 filter hits. Another 1,488 took the inline table branch
  and 6,754 called `insert_large_key`. These counts cover 13,306 of the
  13,345 object members. Specialized record paths can bypass this routine.
- There were zero calls to `DomCodePage::publish`, including cache lookups.
  The same probe recorded one call for GeoNames. The small Twitter timing
  difference between policies cannot be credited to generated code.

The probes retained duplicate detection and DOM construction. Counts
describe work performed and do not apportion the remaining time between
validation, node storage and other parsing costs.
