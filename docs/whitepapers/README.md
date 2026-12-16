# HOSQ technical papers

1. [Higher-order schema queries in C++20](schema.pdf) · [Typst](schema.typ) · [Worked example](example.cc) · [Context overloads](context.cc)
2. [JSON DOM construction on bounded input](dom.pdf) · [Typst](dom.typ) · [Block measurements](current.csv)

Report 01 uses the single-owner Document API. The array example deliberately exercises the internal `decode::detail::collect` step for candidate matching. Report 02 describes the local December 13, 2026 working tree based on `ff596b3dcbe21d1cb81d7108618b54c9535f3049`, including uncommitted header and benchmark changes. The commit alone does not identify the measured sources. Use `inputs.sha256` to check them. The first report revisits the example in [the earlier draft](https://github.com/gen740/hosq/blob/5a6d901/docs/whitepaper.typ) using the current variant API.

## Read or build

From the HOSQ root, using Typst 0.14.2 with Libertinus Serif and DejaVu Sans Mono available, run

```sh
P="$PWD/docs/whitepapers"
typst compile "$P/schema.typ" "$P/schema.pdf"
typst compile "$P/dom.typ" "$P/dom.pdf"
W=$(mktemp -d)
clang++ -std=c++20 -Iinclude "$P/example.cc" -o "$W/check" && "$W/check"
clang++ -std=c++20 -DHOSQ_TEST_ONLY_SLOW_PATH -Iinclude "$P/example.cc" -o "$W/ordinary" && "$W/ordinary"
clang++ -std=c++20 -Iinclude "$P/context.cc" -o "$W/context" && "$W/context"
clang++ -std=c++20 -DHOSQ_TEST_ONLY_SLOW_PATH -Iinclude "$P/context.cc" -o "$W/context-slow" && "$W/context-slow"
(cd "$P" && python3 summary.py)
```

The example checks storage at compile time, empty input arrays, ordered alternatives, named fields in reverse wire order, and a MessagePack round trip. The context example checks the inferred access mode and counts calls to overloaded and mutable-only stores. The example in Section 5 also varies the payloads accepted by the final store and checks which upstream overload runs. Keep assertions enabled.

## Evidence for report 02

- `current.csv` records the main comparison against yyjson 0.12.0. `fresh.csv` repeats the comparison with 0.5.1. Both use simdjson 5.0.2. Each contains 27 inputs × 8 variants × 15 blocks.
- `ablation.csv` contains 14 input/build combinations from a separate experiment with the 0.5.1 comparator. `experiment.py` uses fresh temporary headers to exclude indexing, reuse probes or adjacent records. The no-index build also removes indexed object reuse. The no-reuse build stops probing but can still register completed objects. The no-records build suppresses the adjacent-object probe in the main loop. The binaries run sequentially, so cross-build differences include layout and machine noise.
- `trace.txt` records successful native row returns in a separate instrumented build. `trace.py` adds a counter after the generated call. It counts rows across the entire document, excluding failed matches and key or string-array kernels. No timing comes from this build.
- `summary.py` checks the complete block sets and recomputes the reported ratios. Page 7 uses only the standard group for seven cases, then standard and profile for fourteen. The two timing columns of the table on page 6 are wall-clock microseconds per document. Row costs divide those times by 8,192.
- The 15 block means come from the same process per input. Variant order is shuffled with seed 504. Iterations per block equal floor(24,000,000 / input bytes), clamped to 24–4,000. Warmup runs half that count. The suite verifies serialized values before timing. It measures full DOM construction, including fresh destruction, with no timed traversal. The results do not estimate cold-start latency.

## Repeat the measurements

To reproduce report 02 exactly, use the original source snapshot and verify it with
`shasum -a 256 -c docs/whitepapers/inputs.sha256` from its root. The manifest
records the original paths. Current inputs and headers can yield different timings.
With the current checkout, [generate the benchmark inputs](https://github.com/gen740/hosq-bench#benchmark-inputs)
before running the experiment. It reads `$ROOT/../hosq-bench/build/bench/read` by default.
For another directory, set `HOSQ_BENCH_READ_DIR` to its absolute path.

Use a supported ARM64 Mac, Clang 23.1.5, Python 3.10 or newer and an executable temporary directory. The compiler selected `apple-m3`. The indexed route requires NEON and standard-library support for `resize_and_overwrite`. The benchmark uses C++23. The library example above uses C++20.

Set `D` to a directory containing the [simdjson 5.0.2 amalgamation](https://github.com/simdjson/simdjson/tree/v5.0.2/singleheader), the [pinned Twitter input](https://raw.githubusercontent.com/simdjson/simdjson/d809a72c15b21f1bea31da08134e5c7f66abf836/jsonexamples/twitter.json), and the [yyjson 0.5.1 sources](https://github.com/ibireme/yyjson/tree/0.5.1/src). Set `NEW` to the [yyjson 0.12.0 source directory](https://github.com/ibireme/yyjson/tree/0.12.0/src). Use absolute paths. Verify inputs against the manifests before comparing times.

```sh
set -e
export ROOT="$PWD" D NEW
P="$ROOT/docs/whitepapers"
if [ -d bench/json_dom ]; then
  shasum -a 256 -c "$P/inputs.sha256"
  HARNESS="$ROOT/bench/json_dom"
  export HOSQ_BENCH_READ_DIR="$ROOT/bench/read"
else
  BENCH="${BENCH:-$ROOT/../hosq-bench}"
  HARNESS="$BENCH/studies/json_dom"
  export HOSQ_BENCH_READ_DIR="${HOSQ_BENCH_READ_DIR:-$BENCH/build/bench/read}"
  python3 "$BENCH/support/workloads/fixtures.py" "$HOSQ_BENCH_READ_DIR"
fi
(cd "$D" && shasum -a 256 -c "$P/dependencies.sha256")
(cd "$NEW" && shasum -a 256 -c "$P/yyjson-0.12.sha256")
W=$(mktemp -d)
cp -R include "$HARNESS" "$W/"
cd "$W"
clang++ -std=c++23 -O3 -DNDEBUG -mcpu=native -c "$D/simdjson.cpp" -o simdjson.o
build_comparison() {
  clang -O3 -DNDEBUG -mcpu=native -c "$1/yyjson.c" -o "$2.o"
  clang++ -std=c++23 -O3 -DNDEBUG -mcpu=native -DHOSQ_ENABLE_JSON_DOM_JIT=1 \
    -Iinclude -iquote "$1" -iquote "$D" json_dom/compare.cc simdjson.o "$2.o" -o "$3"
  python3 -B "$HARNESS/run.py" "$W/$3" "$D/twitter.json" > "$4"
}
build_comparison "$NEW" latest compare-new current.csv
build_comparison "$D" yyjson compare fresh.csv
python3 -B "$P/experiment.py"
python3 -B "$P/trace.py" >trace.txt
python3 "$P/summary.py"
```

Implementation references use paths relative to `include/hosq/`. Reader symbols in report 02 live in `format/json/reader.hh` unless otherwise indicated. See [the DOM parser guide](../json-dom-parse.md) and [the benchmark harness](https://github.com/gen740/hosq-bench/blob/main/studies/json_dom/compare.cc).
