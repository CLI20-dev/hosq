# Local revision comparisons

After `./bench/setup.sh`, pass `bench/.deps/src/yyjson/src/yyjson.c` to `--yyjson-source`. Pull requests no longer trigger measurements or automated comments.

`run.py --base BASE_CHECKOUT --head HEAD_CHECKOUT --output OUTPUT --yyjson-source PATH/TO/yyjson/src/yyjson.c
--repository OWNER/REPO --base-sha FULL_SHA --head-sha FULL_SHA --run-id NUMBER`
builds this same standalone C++23 harness against each checkout's `include/`.
CMake, a configured Google Benchmark package, and yyjson 0.12.0 are required. For reproducibility, use yyjson commit `8b4a38dc994a110abaec8a400615567bd996105f`. Both builds use
`-O3`, `NDEBUG`, and `HOSQ_USE_FAST_FLOAT=1`; the compiler and dependency environment
must be identical. The runner retains verbose build logs, CMake caches, compile
commands, verification output, and every raw Benchmark JSON/log in OUTPUT.

The eight workloads use four layouts of the same [2,048 records](../comparison/projection_input.hh).
The [field projections and checksums](../comparison/projection.hh) are shared with
the library comparisons. The report retains the historical `_randomize` names
for the shuffled layouts.
Reads include preparing the input with `assign`, parsing and consuming the
selected fields. Use revisions with the Document API for both runs.
FNV-1a input hashes, byte counts, and parser checksums must agree across
revisions before timing starts. This scope does not measure invalid-input safety
or every API. Workload changes should be checked against the comparison sources.

Each workload runs in four separate processes, base/head/head/base (ABBA).
Defaults are five repetitions per process, minimum 0.15 seconds per repetition,
no warmup: ten CPU and wall samples per revision. `--repetitions`, `--min-time`,
and `--warmup` override these values. Results use medians; `cv_percent` is sample
standard deviation / mean of CPU time × 100 across all repetitions. CPU timing
is the primary comparison; wall timing supplies scheduling context. Hosted
runners are noisy, and repetitions within one process are correlated. This is
report-only evidence without regression thresholds or a pass/fail judgment.
Build, parse, verification, and measurement errors fail the runner.

The same [writer benchmark](../comparison/README.md#measure-writing) is also
compiled against each checkout. Its eight fixtures include a seeded mix of plain and escaped records and verify the compact output
byte for byte before timing. The builds run serially in the order base,
head, yyjson, yyjson, head, base on one runner. The yyjson reference uses the
head binary. Time includes output allocation and excludes input preparation
and output release.

`report.json` uses schema version 1 with repository, full base/head SHA, integer
run ID, protocol metadata, and exactly eight reader cases. Each reader case has `name`, `bytes`,
`input_hash` (decimal FNV-1a uint64 string), and `base`/`head` objects containing
`cpu_ns`, `wall_ns`, `cv_percent`, `samples`, and `processes`. `report.md` is a
local human-readable rendering. The additional `writer_cases` array contains
one row per fixture with base, head and yyjson statistics.

Run analytical fixture tests with `python3 -m unittest discover -s bench/studies/performance -p 'test_*.py'`.
