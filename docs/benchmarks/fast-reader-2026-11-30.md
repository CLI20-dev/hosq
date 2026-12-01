# FastReader, DOM and CompactWriter benchmarks

## Fixed-width decimal point insertion

CompactWriter shifts the integer digits one byte left when inserting a decimal
point in a fractional binary64 value. For one to four integer digits, Apple
Clang now emits inline loads and stores on arm64 and x86-64. Longer prefixes
use the existing variable-length move. All 2,048 values in the six-decimal
fixture use these short moves.

Median CPU time in µs from the public writer benchmark on an Apple M3 Max
(Apple Clang 21, `-O3`). Six rounds covered every ordering of the previous
revision (`9157121`), this change and yyjson 0.12.0. Each cell is the median
of six process medians, with three repetitions per process and a 0.10 s
minimum. Each implementation writes a fresh buffer and verifies the complete
fixture before timing. Input preparation and output destruction are excluded.

| Fixture | Previous PR (µs) | This change (µs) | yyjson (µs) | Median paired change |
|---|---:|---:|---:|---:|
| Six-decimal doubles | 42.333 | 34.213 | 32.730 | -19.19% |
| ASCII records | 95.750 | 86.940 | 88.482 | -14.09% |
| Escaped UTF-8 records | 111.333 | 106.793 | 131.981 | -6.32% |
| Mixed records | 113.391 | 99.315 | 116.894 | -6.51% |
| Integer-valued doubles | 13.926 | 13.850 | 11.976 | -1.99% |
| Single record | 0.147 | 0.150 | 0.103 | -0.90% |
| Unsigned integers | 9.119 | 8.916 | 8.644 | -3.11% |
| Long text | 2.370 | 2.319 | 4.981 | -2.61% |

The six-decimal, ASCII-record and mixed-record fixtures improved in all six rounds. Integer-valued doubles, unsigned integers and long text do not exercise the changed move.

## CompactWriter ASCII record strings

On little-endian AArch64 with NEON, the record string encoder classifies and
copies 16 bytes with one vector load and store. Apple Clang emits `umaxv` to
test whether any byte needs escaping or UTF-8 validation. Only a positive
test reaches `shrn`, `rbit` and `clz` to locate the first such byte. When
fewer than 16 bytes remain, the final full-width load and store end exactly
at the string boundary. The loop no longer selects a variable step per block.
Other targets retain the portable byte comparisons.

CPU time in µs per 2,048 records on an Apple M3 Max, using the public writer
benchmark with freshly allocated output and prebuilt typed values or yyjson
0.12.0 DOM. Each implementation verifies the output bytes against the same
fixture. Eight rounds balanced implementation order across four process
positions. Each cell is the median of eight process medians (three repetitions
per process, 0.12 s minimum). The last column is the median of the eight
within-round percentage changes against the preceding PR revision.

| Fixture | Before UTF-8 change (`d980451`) | Previous (`a4f0d9e`) | This change | yyjson | Paired vs previous |
|---|---:|---:|---:|---:|---:|
| ASCII | 58.639 | 60.153 | 57.842 | 59.134 | −2.98% |
| Escaped UTF-8 | 119.391 | 75.653 | 73.822 | 89.077 | −2.60% |
| Mixed | 91.057 | 73.325 | 69.074 | 76.914 | −5.84% |

ASCII was faster than the preceding revision in all eight rounds. Against
`d980451` it was faster in five rounds with a median paired change of −0.99%.
The ASCII result is back in the range measured before the UTF-8 change.

## Fixed-width UTF-8 copies and sampled branch misses

Apple Clang's arm64 code called `_memcpy` once per non-ASCII code point
because the copy width came from a runtime variable. yyjson 0.12.0's
`write_str` uses fixed-width loads and stores. CompactWriter now checks
continuation bytes and Unicode scalar bounds for each width. The generated
three-byte path uses `strh` and `strb` and needs no input padding.
[yyjson string writer](https://github.com/ibireme/yyjson/blob/8b4a38dc994a110abaec8a400615567bd996105f/src/yyjson.c#L8688-L8750)

On the same M3 Max, Instruments profiled a child process encoding the same
2,048 escaped records 40,000 times per binary. The table counts user-process
`discarded_cond_branch` samples from CPU Counters' Discarded Sampling mode.
One trace was recorded per binary. Sample totals depend on sampling and do
not give a branch miss rate.

| Conditional branch miss samples | Previous PR | Width-specific UTF-8 | Both changes |
|---|---:|---:|---:|
| Whole process | 8,926 | 7,994 | 4,306 |
| Attributed to libc++ integer digit emission | 4,123 | 4,062 | 4,235 |

In the width-specific prototype, 3,762 samples landed on one `b.lo`.
This was the scalar loop searching for the first special byte after the
16-byte test had already found a match. The record writer now reuses the
comparison bits to locate that byte with `rbit` and `clz`. It stores the
block inside the tentative row, where the suffix can be overwritten or the
row discarded. Only the validated prefix counts as output. Short inputs keep
the bounded scalar loop.

To reproduce the profile, build the escaped-record fixture from
`bench/comparison/writer.cc` with Apple Clang `-O3 -gline-tables-only`.
Decode once, verify one encode against the fixture, then loop 40,000 times
over `encode_document(rows)`, passing each output pointer to
`benchmark::DoNotOptimize` and calling `benchmark::ClobberMemory`.
In Instruments CPU Counters select user space and **Discarded Sampling**.
For the CLI recording options these are `countingLevel=EL0` and
`selectedCountingMode={analysisMode: bottleneck, countingMode: discarded_sampling}`.
Export `SamplingModeSamples` and select the child process and event
`discarded_cond_branch`. Resolve the recorded PC relative to the driver image
load address before comparing it with the disassembly.

The table below measures public API CPU time (µs per output document) without
Instruments. Each cell is the median of ten samples across two processes on
the same M3 Max. The previous PR revision is `d980451`. Both implementations
start with prebuilt input and verify each complete output against the fixture.

| Fixture | Previous PR (µs) | This revision (µs) | yyjson 0.12.0 (µs) |
|---|---:|---:|---:|
| single | 0.105 | 0.105 | 0.070 |
| records | 59.147 | 67.962 | 59.860 |
| escaped_records | 122.286 | 78.919 | 89.501 |
| mixed_records | 92.991 | 77.532 | 77.615 |
| uint_array | 6.396 | 6.328 | 5.947 |
| whole_reals | 9.877 | 9.775 | 8.157 |
| decimal_reals | 29.642 | 29.522 | 22.344 |
| long_text | 1.685 | 1.716 | 3.509 |

ASCII-only records were 14.9% slower in this comparison. A separate
ten-sample run of the three record fixtures measured 60.4 to 61.5 µs for
ASCII and 120.8 to 76.0 µs for escaped names. The next sampled hotspot is
integer digit emission. A prototype using four-digit groups for large
unsigned fields slowed the ASCII workload to 69.0 µs, so this revision keeps
the existing integer formatter.

ASan/UBSan checks covered 8,413,360 UTF-8 byte sequences, 90,000 bounded
escaped tails and 40,000 unaligned prefix copies ending at allocator redzones.

## Validation, copies and record branches

Each plain 16-byte block in a record string is checked and copied while the
writer holds a cursor into the tentative row. Non-ASCII sequences and JSON
escapes are handled in the same row. A row that exceeds the window is replayed
on its own. The encoder uses the schema to reserve room for keys, delimiters
and numeric fields once per row. Strings then consume the variable space.
For ordinary string values, validation can skip an ASCII run even after a
character that needs escaping. Invalid input retains the token writer's
diagnostic and its exact output prefix.

Median CPU µs per output document on an Apple M3 Max, ten samples across two
processes per cell in forward and reverse implementation order. The baseline is
the preceding PR commit `61f6eff`. Both writers start with prebuilt input,
allocate a fresh buffer and must match the same expected bytes. The mixed case
uses a separately seeded generator to choose plain or escaped names per row.

| Fixture | Previous PR (µs) | This revision (µs) | yyjson 0.12.0 (µs) |
|---|---:|---:|---:|
| single | 0.123 | 0.113 | 0.075 |
| records | 86.849 | 70.362 | 63.543 |
| escaped_records | 295.710 | 132.426 | 93.195 |
| mixed_records | 274.685 | 101.075 | 82.489 |
| uint_array | 7.237 | 7.049 | 6.146 |
| whole_reals | 10.117 | 10.410 | 8.521 |
| decimal_reals | 30.782 | 30.228 | 24.517 |
| long_text | 5.982 | 1.725 | 3.908 |

In a separate controlled ASCII run, two-pass validation and copying took
75.7 µs, field-by-field capacity checks took 64.1 µs, and the combined
implementation took 59.9 µs. Each variant reverted only the named change.
An explicit compiler-vector version reduced the two block loads in the arm64
assembly to one but took 62.2 µs. The portable loop was retained. These
measurements report CPU time. Hardware branch-miss counts were not collected.

## Fractional binary64 and fixed-key record arrays

CompactWriter writes the keys and scalar values of plain, fixed-key records
directly into the output string. The schema supplies field order and types.
If a row needs escaping, contains an absent field or raises an error, the
writer commits the preceding rows and passes the remainder to the ordinary
encoder. This preserves the partial output and diagnostic offset.

The fractional formatter ports the regular-spacing candidate selection and
grouped digit emission from yyjson 0.12.0. For non-integral binary64 values
with magnitudes from 0.001 up to 2^52, twenty exact normalized powers fit in
160 bytes. Targets with a native 128-bit integer multiply use that table.
Powers of two, ambiguous rounding boundaries and values outside the range use
the existing shortest formatter. The source carries the upstream MIT notice.
[yyjson conversion](https://github.com/ibireme/yyjson/blob/8b4a38dc994a110abaec8a400615567bd996105f/src/yyjson.c#L7576-L7640)

Median CPU time on an Apple M3 Max, comparing the previous PR revision
`25cee94` with the same seven writer fixtures. Each cell has ten samples in
two processes, with the implementation order reversed on the second pass.
The public HOSQ encoder starts from typed values and yyjson starts from its
immutable DOM. Timing includes allocation and writing to a fresh output
buffer. Both outputs must match the complete fixture before timing.

| Fixture | Previous PR (µs) | This revision (µs) | yyjson 0.12.0 (µs) |
|---|---:|---:|---:|
| Single record | 0.212 | 0.116 | 0.074 |
| 2,048 ASCII records | 261.678 | 80.585 | 61.753 |
| 2,048 escaped UTF-8 records | 330.661 | 300.035 | 91.997 |
| 2,048 unsigned integers | 6.374 | 6.698 | 6.325 |
| 2,048 integer-valued doubles | 9.711 | 9.820 | 8.884 |
| 2,048 doubles with six fractional digits | 61.880 | 31.299 | 24.469 |
| 16 KiB text | 6.048 | 6.010 | 3.894 |

The ASCII records have fractional scores and require no string escaping.
The escaped workload falls back on its first row. The unsigned integer array
took 5.1% longer in this run. The earlier 69.7 µs ASCII result came from a
four-field prototype that also called yyjson for the score. The table measures
the generic encoder in this revision.

## Bulk numeric arrays and borrowed record arrays

On an Apple M3 Max, each cell is the median CPU time for one output document
across ten samples in two processes. The baseline is the previous PR revision
`e8e7997`. All three writers used the same fixtures in forward and reverse
implementation order. Timing includes output allocation and writing. Input
preparation and output release are outside the timer. Each writer must reproduce
the fixture byte for byte.

| Fixture | Previous PR (µs) | Updated (µs) | yyjson 0.12.0 (µs) |
|---|---:|---:|---:|
| Single record | 0.250 | 0.208 | 0.071 |
| 2,048 ASCII records | 301.814 | 256.056 | 59.569 |
| 2,048 escaped UTF-8 records | 364.109 | 316.243 | 90.049 |
| 2,048 unsigned integers | 18.769 | 6.262 | 6.092 |
| 2,048 integer-valued doubles | 19.104 | 9.282 | 8.060 |
| 2,048 doubles with six fractional digits | 71.743 | 60.812 | 22.345 |
| 16 KiB text | 5.762 | 5.780 | 3.562 |

For standard numeric arrays, the element type selects the formatter at compile
time. CompactWriter enters the container once and emits digits and separators
through a cursor, in blocks of at most 1,024 elements. Integer-valued doubles
use the same scalar formatting rules as before. Fractional conversion remains
a substantial part of the six-decimal workload.

For the two record workloads, the standard value encoder can borrow the
contiguous row storage. Global C++ allocation calls per document decreased
from 2,062 to 13 for ASCII records and from 2,063 to 14 for escaped records.
Custom input views and element encoders retain their original evaluation
semantics. The alias regression test covers writing into a later row's own
string. [JSON corpus verification](../../tests/json_corpus/README.md)

## Integer-valued binary64 output

yyjson 0.12.0 recognizes integer-valued doubles, emits their decimal digits
through the integer formatter and appends `.0`. Other normal values go through
its binary-to-decimal conversion, which uses Schubfach. HOSQ can use the same
integer shortcut for values below 2^53 in magnitude when fixed notation is
guaranteed to be shortest. Other values keep the platform's shortest
`std::to_chars` representation, including its exponent spelling. Fractional
values already carry a decimal point or exponent, so the writer can skip the
suffix scan. [yyjson binary64 writer](https://github.com/ibireme/yyjson/blob/8b4a38dc994a110abaec8a400615567bd996105f/src/yyjson.c#L7875-L7920)

| Prebuilt input | CompactWriter at `2d5c31a` (µs) | Updated (µs) | yyjson (µs) |
|---|---:|---:|---:|
| 2,048 signed integer-valued doubles | 43.32 | 20.70 | 9.39 |
| 2,048 doubles with six fractional digits | 81.29 | 78.07 | 25.21 |
| 2,048 records with ASCII names and fractional scores | 322.42 | 331.57 | 69.85 |
| 2,048 records with escaped and UTF-8 names and fractional scores | 397.03 | 385.47 | 103.77 |

The Apple M3 Max measurements used ten CPU samples per cell, five per process,
with the second pass in reverse implementation order. Both implementations
verified every output byte before timing. The 52.2% reduction is specific to
the whole-number fixture. The smaller changes for fractions and mixed records
were comparable to the 3.9–7.3% coefficients of variation in those runs.
A differential test under ASan and UBSan matched the original formatting on
803,646 finite binary64 inputs, including signed zero, values adjacent to
powers of ten, random bit patterns and exact integers.

The comparison build enables bundled fast_float v8.2.10. A separate compiled
`FastReader::parse_number<double>` probe selected fast_float's JSON
`from_chars` backend with `HOSQ_USE_FAST_FLOAT=1`, and libc++'s floating
`from_chars` with the option set to zero. Input setup occurs outside all writer
timings. [HOSQ number parsing](../../include/hosq/detail/number_parse.hh)

## CompactWriter scalar and string output

The baseline is the immediately preceding writer optimization, PR revision `28456bf`, rebuilt with the same five fixtures. Each cell is the median CPU time to produce one complete JSON buffer. The benchmark uses Apple Clang 21 with `-O3 -DNDEBUG` on an Apple M3 Max. Each implementation ran for five repetitions with a minimum of 0.10 s per repetition, then the three implementations ran in reverse order for five more. HOSQ starts from prebuilt typed values and yyjson from its prebuilt immutable DOM. Timing includes output allocation and ends before output release. Both results must equal the input fixture byte for byte.

| Fixture | CompactWriter at `28456bf` (µs) | CompactWriter updated (µs) | yyjson 0.12.0 (µs) | HOSQ CPU time reduction |
|---|---:|---:|---:|---:|
| Single record | 0.328 | 0.250 | 0.074 | 23.6% |
| 2,048 records with ASCII names | 433.70 | 316.34 | 64.08 | 27.1% |
| 2,048 records with escaped and UTF-8 names | 539.83 | 381.10 | 95.96 | 29.4% |
| 2,048 unsigned integers | 46.63 | 20.02 | 6.47 | 57.1% |
| 16 KiB text with an escaped newline and UTF-8 suffix | 53.86 | 6.04 | 3.81 | 88.8% |

The unsigned-integer assembly probe used to call both `CompactWriter::write` and `CompactWriter::commit` after formatting. The built-in writer now appends the formatted literal directly. For strings, a bounded 16-byte scan finds spans that can be copied in one append. Apple Clang emitted a 128-bit load and byte-wise NEON comparisons in the scan. A string whose first special byte is an escape benefits even when most of the text following it is plain.

The default string terminal can read stored strings by reference when the writer and input view opt in. Custom pipelines and custom input views retain their own dispatch. Counting calls to global `operator new` while writing the ASCII records showed a decrease from 4,110 to 2,062 calls per document. Escaped records decreased from 4,111 to 2,063. The enclosing array pipeline still takes its input by value, copying the records and their owned names once.

A seeded differential run compared 32,000 mixed writer sequences. A separate guard-page run placed 1–65 bytes of input immediately before an inaccessible page and tried every byte value at every position (549,120 cases). The updated build ran under ASan and UBSan. Both runs matched their baseline output and diagnostics. [Build and run the writer benchmarks](../../bench/comparison/README.md#measure-writing)

## Earlier CompactWriter optimization

Each row measures delivery of one freshly allocated JSON output buffer. HOSQ starts from typed records with an unsigned integer, string, double and boolean. yyjson 0.12.0 starts from its immutable DOM with write flags 0. Both are prepared outside the timer from the same deterministic fixture. Both writers must produce the fixture byte for byte. Output allocation and writing are timed, with output release paused in batches of 16. These public entry points start from different in-memory representations.

| Fixture | CompactWriter before (µs) | CompactWriter after (µs) | yyjson (µs) | HOSQ CPU time reduction |
|---|---:|---:|---:|---:|
| Single record | 1.075 | 0.306 | 0.067 | 71.5% |
| 2,048 records with ASCII names | 906.7 | 412.0 | 57.8 | 54.6% |
| 2,048 records with escaped and UTF-8 names | 1,016.1 | 507.1 | 86.8 | 50.1% |

The baseline is PR revision `57dbdbc`. Measurements used Apple Clang 21, native arm64, `-O3 -DNDEBUG` and Google Benchmark 1.9.5 on an Apple M3 Max. Each cell is the median of ten CPU samples in separate processes, five repetitions per implementation at a minimum of 0.10 s followed by the reverse order. [Build instructions and workload definitions](../../bench/comparison/README.md#measure-writing)

An arm64 placement-construction probe for the default writer showed a 24,576-byte `bzero` and a loop initializing frame members in the baseline. The updated constructor initializes its active state with fixed stores. Frames are initialized on container entry, and object size decreased from 24,656 to 3,152 bytes. A constant-key probe emitted the complete bytes `,"id":` as a single static literal. Semantic strings append the plain prefix directly and validate the remaining UTF-8 before writing. Numeric text and the optional floating-point `.0` suffix stay in the formatting buffer. In the comparison build, yyjson can use the string subtype recorded during parsing to copy eligible DOM strings directly. [yyjson immutable writer at the measured revision](https://github.com/ibireme/yyjson/blob/8b4a38dc994a110abaec8a400615567bd996105f/src/yyjson.c#L9124-L9145)

A seeded differential check compared output bytes and error code, offset and detail on 32,000 writer sequences against `57dbdbc`, with ASan and UBSan enabled on the updated build. Cases mixed valid and invalid UTF-8, controls, signed and unsigned integers, arbitrary binary64 bit patterns, incomplete scalar writes, and finished or nested writers. Regression tests cover escaped constant keys, a string view into a growing output buffer, UTF-8 failures before punctuation is emitted, and derived writers that intercept scalar writes.

## Processing 32 typed counts

The application takes 32 dispersed JSON Pointer strings and returns the sum of their `payload.count` values modulo 2^64. HOSQ resolves each pointer and calls `decode_into(types::value::Uint64)` on its selection. yyjson resolves the same pointer, checks its unsigned tag and reads the already materialized integer. All 2,048 typed values and the final batch sum are checked before timing. The source-only DeferredDom is the preceding prototype with the same strict validation.

| Implementation | Prebuilt DOM to sum (µs) | Input JSON to sum (µs) |
|---|---:|---:|
| DeferredDom, source only | 1,348.95 | 2,174.2 |
| DeferredDom, checkpointed tape | 3.77 | 943.1 |
| GenericDom | 2.45 | 983.7 |
| yyjson 0.12.0, standard JSON Pointer | 71.84 | 298.6 |
| yyjson 0.12.0, application-built row index | 0.756 | 230.3 |

These are median CPU times per batch on the Apple M3 Max with the compact 2,048-record fixture, Apple Clang 21 and `-O3 -DNDEBUG`. Each implementation ran in its own process with five repetitions of at least 0.10 s, then again in reverse implementation order. The first column reuses a prebuilt DOM. The second includes parsing, DOM and index construction, and the same computation, with the timer paused during destruction. Query generation is outside both timers.

The row-index control spends one pointer per top-level record (16 KiB for this fixture) and fills the vector with one `yyjson_arr_foreach` pass. Each request still parses its row ordinal and resolves the member suffix with `yyjson_ptr_getn`. It caches neither count nodes nor values. This isolates the benefit of efficient random access for this array-shaped workload. The checkpointed tape took about 19 times less processing time than yyjson's standard pointer and about five times as long as yyjson with the row index. Sequential whole-array projection is measured separately in the five-field benchmark. [Build and run the processing cases](../../bench/comparison/README.md)

## DeferredDom preorder tape

On the 2,048-record compact fixture (493,912 bytes), a warm lookup of `/2047/payload/count` took 121 µs in the preceding source-only DeferredDom, 6.93 µs in a subtree-link prototype, and 0.126 µs with checkpoints for every 32nd array child. The HOSQ variants implement the same public lookup and strict duplicate-key checks. yyjson 0.12.0 used `yyjson_read` with flags 0 and `yyjson_ptr_getn`. All implementations checked the selected values across every row before timing.

| DOM operation | Source-only DeferredDom | Subtree links only | DeferredDom with checkpoints | GenericDom | yyjson |
|---|---:|---:|---:|---:|---:|
| Build + destroy (µs) | 1,008.9 | 1,060.3 | 1,174.8 | 1,208.1 | 273.9 |
| First row (ns) | 132.3 | 52.4 | 57.0 | 37.3 | 23.1 |
| Last row (ns) | 121,012 | 6,927 | 126.3 | 44.6 | 8,275 |
| 32 dispersed lookups on a prebuilt DOM (µs per batch) | 1,588.5 | 85.7 | 3.37 | 1.49 | 92.4 |
| Build + 32 dispersed lookups + destroy (µs) | 2,703.8 | 1,235.6 | 1,097.2 | 1,252.2 | 377.9 |

Each cell is the median of ten CPU times on a shared Apple M3 Max with Apple Clang 21, arm64, `-O3 -DNDEBUG`, Google Benchmark 1.9.5. Each variant ran in its own process, five repetitions at a minimum of 0.10 s, then all variants ran again in reverse order. The build-only and combined rows are independent measurements and their variation exceeds the cost of 32 warm lookups in the checkpointed build. Absolute times also vary between experiment runs. [Build instructions and case definitions](../../bench/comparison/README.md)

The tape stores a source offset, source length and the position after the entire subtree for each value. It is built during validation. Scalar spelling is retained and object keys are decoded on demand. An isolated sibling-step probe compiled to `madd` for the 24-byte entry address and `ldr` at offset 16 for the link. yyjson's non-flat array probe advanced the pointer using the node tag and subtree byte size. A table entry for every 32nd direct child lets HOSQ start at the nearest checkpoint and follow at most 31 links. Wide object lookups still scan sibling names.

On this fixture the tape increased build time by 16.4% over the preceding DeferredDom. It cut the time for a build and 32 dispersed lookups by 59.4%. yyjson built the DOM more quickly and retained the lead for the combined operation. With the input fixture excluded, live heap bytes after construction were 508,064 for source-only DeferredDom, 1,295,072 for checkpointed DeferredDom, 1,917,088 for GenericDom and 1,835,008 for yyjson. These are live allocation sizes reported by macOS `malloc_size`, including allocator rounding. HOSQ was measured through C++ allocation hooks and yyjson through its allocator interface.

In a separate construction-only control, eleven randomly ordered before/after pairs in one process gave a median 62% increase for a two-field object (0.167 and 0.273 µs per build), a 4% increase for a 4,096-key object, and less than 1% change for a 128 KiB ASCII scalar. Percentages use the median of the paired ratios.

Across C++20 and C++26, 1,338 tests passed and two platform-dependent long-double cases skipped. The new test covers nested captured arrays at both sides of checkpoint boundaries, escaped names, empty containers and out-of-range indices. The final DOM agreed byte-for-byte with the previous version on diagnostics, source slices and lookup results for 18,000 generated inputs under ASan and UBSan.

## Earlier direct child indexing and shuffled projections

Both builds in this comparison are based on main `575abf076e3c1040e4c9ff98cee914b85b427902`. “Before” includes the ordered-prefix and numeric-block optimizations in the preceding experiment. The same executables, byte sequences, compiler, and benchmark dependencies were used for both builds. Apple M3 Max, arm64, Apple Clang 21, `-O3 -DNDEBUG`, no LTO, Google Benchmark 1.9.5, yyjson 0.12.0 with read flags 0. Each cell is the median of ten CPU times, five repetitions per process with a minimum of 0.10 s per repetition, running separate processes in forward and reverse implementation order. [Workload definitions and build instructions](../../bench/comparison/README.md)

| Projection, 2,048 records | Before (µs) | After (µs) | yyjson (µs) |
|---|---:|---:|---:|
| Five fields, compact, shuffled | 382.7 | 290.0 | 240.4 |
| Five fields, compact, fixed | 231.7 | 217.1 | 228.6 |
| Five fields, pretty, fixed | 340.2 | 331.0 | 296.3 |
| ID only, compact, fixed | 141.6 | 121.7 | 220.8 |

The intermediate build from before ordered-prefix probing measured 357.2 µs on the same shuffled input. The updated five-field projection is 18.8% faster than that build by elapsed CPU time. Within one process, 28 randomized-order pairs of 32-document batches gave median CPU time reductions of 21.4% for shuffled compact, 6.6% for fixed compact, and 1.1% for fixed pretty against the previous working tree. All four checksum components were compared.

FastReader retains the declaration-order probes. After a miss, the existing compile-time key matcher dispatches from the source bytes to the value decoder. Ordinary unknown fields use the built-in structural skip and matching resumes at the next key. Value predicates that may reject a candidate and nonstandard skip adapters keep their ordinary fallback. A prototype that used trie dispatch for the entire object improved randomized order, but regressed fixed compact by 5.4% in a paired run.

| DOM operation | GenericDom before → after | DeferredDom before → after | yyjson |
|---|---:|---:|---:|
| Build + destroy (µs) | 5,005.8 → 979.2 | 1,756.3 → 804.5 | 217.2 |
| Lookup first row (ns) | 42.3 → 31.7 | 107.2 → 108.9 | 18.9 |
| Lookup last row (µs) | 0.0575 → 0.0357 | 101.8 → 102.8 | 7.09 |
| Build + 32 dispersed lookups + destroy (µs) | 4,966.9 → 979.2 | 3,112.0 → 2,167.3 | 285.4 |

GenericDom stores the direct children of each container in contiguous spans. Arrays use direct indexing. Objects with at most eight members use a linear search, and larger objects use binary search on decoded names. Nested capture rebases source ranges while leaving child indices and name offsets relative to their own pools. An arm64 lookup probe compiled the array index into a base address plus the ordinal shifted by five for a 32-byte element. yyjson directly indexes flat scalar arrays; on this array of objects it follows the offsets of preceding nodes.

Both DOMs reuse validation storage at each nesting depth. A small object checks decoded keys against a short list before promoting to hashing. Plain ASCII string bodies are validated without materializing an unescaped copy. Escape sequences, control bytes and Unicode retain strict validation. DeferredDom still searches the source on each query.

A separate allocation probe counted calls to C++ `operator new` during assignment and measured live bytes with macOS `malloc_size`. The input and benchmark setup were outside the counters. For this document GenericDom went from 26,647 to 76 allocations, from 2,080,864 to 1,917,088 retained bytes, and from 2,868,160 to 2,279,056 peak bytes. DeferredDom went from 26,628 to 11 allocations and retained about 508 KB in both builds. These figures include malloc size-class rounding and exclude allocator metadata.

Shape controls used eleven randomly ordered before/after pairs in one process, timing construction, root source length and destruction. Median CPU µs per document:

| Input | GenericDom before → after | DeferredDom before → after |
|---|---:|---:|
| Two-field object | 0.324 → 0.314 | 0.231 → 0.210 |
| Object with 4,096 distinct keys in descending numeric order | 589.7 → 511.5 | 292.5 → 284.1 |
| 128 KiB plain ASCII string | 311.8 → 83.4 | 311.0 → 83.3 |

The C++20 and C++26 suites passed 1,336 tests, with two platform-dependent long-double cases skipped. They cover mixed-order candidate rejection, custom skip handlers, once storage, indexed subtree capture, wide objects, empty siblings and escaped duplicate keys. A separate differential test compared projected values, diagnostics and reader state on 100,000 inputs. The DOM differential test compared the old and new public results on 18,000 generated valid, mutated, truncated and duplicate-key inputs under AddressSanitizer and UndefinedBehaviorSanitizer, including error paths, source slices and pointer lookup results.

## Earlier ordered-prefix comparison on main

This run uses `575abf076e3c1040e4c9ff98cee914b85b427902` as the unmodified main baseline. All three HOSQ builds use that revision's named-field storage semantics. The intermediate build includes the integer, structural-skip and DOM lookup changes described below. The final build also probes known keys in declaration order for FastReader projections with the standard skip fallback. A miss returns to ordinary dispatch. Values with a matching terminal retain the original checkpoint and rollback path.

Measurements were taken on an Apple M3 Max (14 cores), macOS 27.2.1, using Google Benchmark 1.9.5. The compact input is a 493,912-byte array of 2,048 records. The five selected fields are `id`, `payload.name`, `payload.count`, `payload.ratio` and `payload.ok`. Each projection executable checks four checksum components (one for ID only) against Glaze and yyjson before timing. The shuffled benchmark uses the same values and projection schema, with independent permutations of record and payload keys. Values below are median CPU µs per document. Each cell has ten samples, from two separate processes in forward and reverse implementation order, five repetitions per process, minimum 0.10 s per repetition. All binaries use Apple Clang 21, arm64, Release, bundled fast_float for HOSQ and yyjson 0.12.0 with flags 0.

| Projection | main | Intermediate | Final | yyjson | Time reduction from main |
|---|---:|---:|---:|---:|---:|
| Five fields, compact | 367.5 | 299.4 | 237.9 | 236.7 | 35.3% |
| Five fields, pretty | 439.0 | 362.1 | 344.8 | 304.0 | 21.5% |
| Five fields, compact, shuffled | 429.5 | 371.0 | 391.6 | 250.7 | 8.8% |
| ID only, compact | 309.2 | 167.4 | 145.4 | 230.0 | 53.0% |

A second harness alternated the intermediate and final five-field decoders inside one process, randomly choosing the first decoder in each pair. Each of 28 pairs per workload timed 32 documents per decoder. Median paired reductions in CPU time were 20.4% (compact fixed), 4.2% (pretty fixed), -7.1% (compact shuffled).

The DOM-only executable checks `/<row>/payload/count` across every row and checks a missing pointer before timing. Build includes assignment and destruction. Lookup resolves a pointer string on an already constructed DOM and consumes the existence result. The combined case constructs the DOM, resolves 32 dispersed pointers, and destroys the DOM on each iteration. Units are explicit because the times span five orders of magnitude.

| Operation | GenericDom | DeferredDom | yyjson |
|---|---:|---:|---:|
| Build + destroy (µs) | 5,201.3 | 1,700.4 | 216.5 |
| Lookup first row (ns) | 44.3 | 107.3 | 18.8 |
| Lookup last row (ns) | 59.8 | 102,124.3 | 7,184.4 |
| Build + 32 lookups + destroy (µs) | 5,089.2 | 3,053.3 | 288.7 |

Both HOSQ DOMs copy and validate the source, including checking duplicate keys. GenericDom builds a sorted index of full JSON Pointers. DeferredDom retains the source and skips preceding elements on each query. yyjson materializes compact nodes and accepts duplicate object keys. On this array of objects, its JSON Pointer implementation follows the offset to each successive element to reach row 2047. The build and combined rows show the cost of obtaining the indexed lookup times. Each is measured independently, so small differences between their medians include run-to-run variation. [Build and run these benchmarks](../../bench/comparison/README.md)

### Assembly and correctness

A non-inlined C++ probe around `FastReader<>::begin_const_scalar_member<"id", true>` and a C probe returning `yyjson_obj_getn(obj, "id", 2)` were compiled with `-O3 -DNDEBUG -S` on arm64. HOSQ checks the five compact bytes `"id":` at object start with a 32-bit load, a byte load, `cmp` and `ccmp`. yyjson reads the node's tag/length, compares the two key bytes with `ldrh` and `cmp`, and advances to the next member on a miss. The probes inspect different stages of the end-to-end pipelines. The tables time the public operations including parsing when applicable.

For skipped containers, a second prototype detects 16-byte runs of digits and numeric separators before computing quote parity. No byte in the tested ASCII interval (comma through digit nine) can start or end a string or container. Apple Clang emitted a 16-lane unsigned maximum reduction (`umaxv.16b`) for this check. Short tails keep bounded reads.

A seeded differential test compared 100,000 projected objects with the intermediate build, including mutations, truncation, repeated keys, missing fields and a value predicate that rejects a candidate. It checked stored values, diagnostic code, offset and detail, current token, expectation and cursor. Structural skip also matched on 220,007 guard-page cases with ASan/UBSan on arm64. The x86-64 Rosetta build passed both corpora using the standard number backend. The tests exercise both an explicitly assigning field on repeated input and the updated built-in named field's once-only storage. On current main with these changes, the combined C++20 and C++26 suite passed 1,330 tests, with two platform-dependent long-double cases skipped.


## Earlier baseline on c4cc07b

Measured on 2026-11-29 and 2026-11-30 (JST) on an Apple M3 Max (14 cores), macOS 27.2.1, arm64, Apple Clang 21.0.0. Baseline HOSQ commit `c4cc07b097e1692536072dcd9c5d91894266f658`. C and C++ used `-O3 -DNDEBUG`, the default CPU target and no LTO. C++ used C++23 and `HOSQ_USE_FAST_FLOAT=1`.

## Application benchmarks

Each row uses the unchanged comparison executable and its fixed-seed 2,048-record input. The executable verifies the HOSQ, Glaze 8.3.0 and yyjson 0.12.0 checksums before timing. The partial projection reads `id`, `payload.name`, `payload.count`, `payload.ratio` and `payload.ok`, skipping `payload.none` and `payload.values`. The timed operation includes parsing, projection, checksum and destruction. HOSQ constructs typed records with borrowed names and structurally skips unknown containers. yyjson copies its input, builds its DOM with flags 0 and looks up the requested fields. [Workload definitions and build instructions](../../bench/comparison/README.md)

Values are median CPU µs per document from Google Benchmark 1.9.5. For each workload, the three implementations ran in separate processes in forward then reverse order, rotating the first implementation between workloads. Each process ran five repetitions with a minimum of 0.10 s each, for ten samples per cell. The final column gives sample standard deviation divided by mean for the two HOSQ builds. CPU affinity was unrestricted on this shared machine.

| Projection | Format | Key order | Baseline | Updated | yyjson | Time reduction | CV before / after |
|---|---|---|---:|---:|---:|---:|---:|
| ID | Compact | Fixed | 346.0 | 184.9 | 243.1 | 46.6% | 2.9% / 4.4% |
| ID | Pretty | Fixed | 429.2 | 281.8 | 356.4 | 34.3% | 4.2% / 8.6% |
| Partial | Compact | Fixed | 416.6 | 341.5 | 273.5 | 18.0% | 4.4% / 2.3% |
| Partial | Pretty | Fixed | 492.8 | 399.3 | 337.3 | 19.0% | 5.2% / 4.5% |
| All | Compact | Fixed | 429.3 | 393.1 | 312.8 | 8.4% | 6.2% / 7.8% |
| All | Pretty | Fixed | 496.2 | 501.6 | 357.6 | -1.1% | 3.1% / 4.8% |
| All | Compact | Shuffled | 512.4 | 494.4 | 311.8 | 3.5% | 5.9% / 5.4% |
| All | Pretty | Shuffled | 609.0 | 604.4 | 437.4 | 0.8% | 2.7% / 2.5% |

The full projections have smaller changes than the ID and partial projections. To resolve them, a supplementary executable linked separately compiled baseline and updated HOSQ workloads in distinct namespaces. It checked their four-part checksums and timed 40 pairs of 32-document batches per case, choosing which build ran first in each pair with a seeded generator. The comparison uses each pair’s CPU time reduction before taking the median.

| Full projection | Median paired time reduction | Interquartile range | Pairs faster out of 40 |
|---|---:|---:|---:|
| Compact, fixed | 2.1% | 1.5–3.3% | 39 |
| Pretty, fixed | 2.6% | 1.3–4.2% | 36 |
| Compact, shuffled | 2.7% | 0.9–4.2% | 34 |
| Pretty, shuffled | 2.2% | 1.1–3.0% | 37 |

## Where the time changed

**Structural skip.** A word-at-a-time prototype that searched for the next quote or bracket still restarted its scan at every string. The selected implementation classifies eight bytes at once and uses the parity of preceding quotes to discard brackets inside strings. A block containing a backslash resumes escape-aware scanning from that block. Short tails use bounded scalar reads. On arm64 the compiler emitted `cmeq.8b` for classification, `mul` to accumulate quote counts, and `rbit` and `clz` to locate the first unquoted bracket. The former numeric skip loop branched per byte. yyjson processes these payload values through its number and DOM construction paths.

The ID workload was also run with modified payloads. Each sample parsed 750 documents. Values below are medians of four process CPU times per build, ordered baseline–updated–updated–baseline twice. Each executable checked the ID checksum.

| Payload | Baseline µs | Updated µs |
|---|---:|---:|
| Empty object | 104.6 | 109.2 |
| Single small field | 116.5 | 117.8 |
| Full payload plus a plain string | 376.7 | 222.2 |
| Escaped string at the beginning | 403.1 | 232.9 |
| Escaped string at the end | 384.9 | 226.7 |

The empty and single-field controls had slightly higher medians and overlapping sample ranges. The large payloads benefited even with a late escape.

**Integer conversion.** The former `uint64_t` parser emitted `umulh` and a conditional branch for overflow for each eight-digit group. The updated parser accepts the first two complete groups without range checks. It tests the magnitude at the first length that can overflow. In a separate trial that scanned to the delimiter before checking length, a 64 KiB run of overflowing digits was scanned twice. The final implementation hands long runs to the backend after at most 20 digits for `uint64_t`. yyjson’s generated parser unrolls the common integer path into repeated `ldrb`, `sub`, `cmp`, conditional branch and multiply-add instructions. The same sequence is visible inside the DOM reader. [yyjson parser source at the measured revision](https://github.com/ibireme/yyjson/blob/8b4a38dc994a110abaec8a400615567bd996105f/src/yyjson.c#L3944-L3962)

For isolation, a non-inlined translation-unit boundary called each parser on the same 4,096 seeded positive decimal values per digit length. Each value was followed by a comma and zero padding in its storage. HOSQ received a bounded view through the comma and used no padding contract. The yyjson wrapper called `yyjson_read_number`, verified the unsigned tag and extracted the value. Values and returned pointers were checked before timing. Each of twelve samples comprised 128 passes and the implementation order rotated and reversed. Results are median CPU ns per token.

| Digits | Baseline | Updated | yyjson |
|---:|---:|---:|---:|
| 1 | 2.05 | 2.34 | 3.14 |
| 4 | 3.82 | 3.62 | 3.87 |
| 8 | 2.74 | 2.08 | 5.03 |
| 12 | 4.55 | 3.81 | 5.88 |
| 16 | 3.62 | 2.88 | 7.27 |
| 19 | 5.90 | 4.18 | 8.62 |
| 20 | 7.84 | 5.99 | 10.46 |

The one-digit probe took 0.29 ns longer. The 8–20 digit probes benefited from avoiding repeated overflow checks. For 65,536 digits consisting of nines followed by a final one, the baseline, uncapped prototype and final parser took 0.185, 1.502 and 0.180 CPU ns/byte, respectively. For the equivalent leading-zero run those figures were 0.140, 1.309 and 0.178 ns/byte.

The minimal HOSQ probe used for assembly inspection was compiled with the flags above and `-S`. The yyjson C translation unit was compiled separately with the same optimization and CPU target.

```cpp
extern "C" const char* parse_u64(const char* first, const char* end,
                                 std::uint64_t* out) {
  auto r = hosq::json::FastReader<>::parse_number(first, end, *out);
  return r.ec == std::errc{} ? r.ptr : nullptr;
}
```

**Owned typed output.** A separate comparison materialized owned names and vectors of values into the same HOSQ record type on both sides. All fields of all records, including the floating-point bits, were compared before timing. HOSQ used `decode_document_into<FastReader<>>`. yyjson parsed with flags 0 and reserved typed arrays using DOM counts. The FastReader semantic integer path can now establish grammar and value with one bounded integer conversion after scalar resolution. Noncanonical and out-of-range tokens use the existing diagnostic path. Each process measured nine samples of eight parses after a warmup. The table uses the median of the per-process medians, four processes per HOSQ build and eight for yyjson. Units are CPU µs per compact document.

| Order | Baseline | Updated | yyjson to same type |
|---|---:|---:|---:|
| Fixed | 1689.7 | 1197.2 | 372.1 |
| Shuffle | 1691.8 | 1393.2 | 486.4 |

## Correctness checks

The C++20 and C++26 CTest configurations passed on Clang 21.1.8 (1,308 passed, two platform-dependent long-double skips). The skip probe placed 220,007 containers, including malformed and truncated inputs, directly before a guard page. Codes, offsets, cursor, nesting and expectation matched the baseline. A separate signed and unsigned typed-document probe compared stored values, error codes, offsets and diagnostic details across 150,021 inputs. The arm64 skip check used AddressSanitizer and UndefinedBehaviorSanitizer. Both differential corpora also passed in an x86-64 build under Rosetta with the standard number backend. Performance figures above are native arm64 only.

## DOM lookup on the same records

A separate experiment built each DOM once from the 493,912-byte compact input and repeatedly looked up one JSON Pointer. Both HOSQ selections were checked against the decimal spelling of the value returned by yyjson before timing. The baseline includes the integer and structural-skip changes above. The updated indexed lookup compares the validated pointer directly with the sorted index. Deferred lookup consumes pointer components on demand and uses FastReader’s structural skip on the already validated source.

| JSON Pointer | GenericDom before | GenericDom after | DeferredDom before | DeferredDom after | yyjson |
|---|---:|---:|---:|---:|---:|
| `/0/payload/count` | 0.177 | 0.045 | 0.236 | 0.109 | 0.021 |
| `/2047/payload/count` | 0.210 | 0.063 | 516.6 | 120.5 | 7.55 |

Values are CPU µs per lookup on the same arm64 host and compiler. Each process timed seven batches per cell. The table summarizes process medians in baseline–updated–updated–baseline order. Each batch ran 100,000 queries except for the last row’s deferred lookup (150) and yyjson lookup (2,000). HOSQ returns the selected source slice and the harness consumes its length. yyjson returns an existing node and the harness consumes its unsigned value. Repeated lookups use warm data. The indexed HOSQ result includes the benefit of an index built during assignment; construction is outside these timings.
