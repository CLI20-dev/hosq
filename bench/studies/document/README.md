# Document read benchmarks

[Prepare the benchmark inputs](../../README.md#benchmark-inputs) before running these commands.

Run from the repository root with a C++23 compiler that supports GNU inline
assembly. Use the same compiler, flags and input files for both revisions.
Both include directories must implement the single-owner Document API.

```sh
clang++ -std=c++23 -O3 -DNDEBUG -mcpu=native -I"$BASE/include" bench/studies/document/read.cc -o /tmp/before
clang++ -std=c++23 -O3 -DNDEBUG -mcpu=native -Iinclude bench/studies/document/read.cc -o /tmp/after
python3 bench/studies/document/compare.py /tmp/before /tmp/after /tmp/document-results --rounds 10
clang++ -std=c++23 -O3 -DNDEBUG -mcpu=native -Iinclude bench/studies/document/dispatch.cc -o /tmp/dispatch
/tmp/dispatch > /tmp/document-results/dispatch.csv
```

## Seven formats

Each round uses one seed for both builds, shuffles the 12 cases, and alternates
which executable runs first. Every timed operation copies the input with
`assign` and parses a full DOM. Fresh includes destruction. Reuse includes
`reset` with a warmed document. Timing excludes file I/O, the JSON dump for
verification, and the final destruction of the reused document. The runner
checks input size, iteration count and FNV-1a of the complete output **within
each format**. The two builds run in separate processes. The summary reports
microseconds per parse, median paired elapsed-time change, minimum and maximum
change and the number of pairs in which the second build was faster.

## Binary order controls

Each fixture contains 1,024 rows of eight fields. Each row has the same set of
keys and values. The two independent permutations shuffle keys and values by
position, changing their association. Shuffling only keys keeps the sequence
of value tags fixed. Shuffling values changes tags, payloads and field offsets
while holding total bytes and node counts fixed per format. A re-encode must
match each fixture byte for byte before timing. Each of 16 rounds shuffles
the four variants, with 32 reset, assign and parse operations per sample.
These measurements establish sensitivity to order. They do not measure CPU
branch misses or predict a JIT speedup.
