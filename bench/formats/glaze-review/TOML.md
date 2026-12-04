# TOML: benchmark review

The reference input is a record table with five typed fields: signed int32
`id`, `enabled`, double `value`, owned `label`, and variable-length
`std::vector<int32_t> readings`. The root has `version` and a vector of
records. HOSQ uses unordered constant-key `Try` entries; Glaze reflects the
equivalent struct. The generator shuffles each row's field order; vector
lengths range from 0 to 44. Neither decoder assumes sorted keys or uses
fixed-size arrays. The read harness checks every field before timing.

[Exact generator](../case-toml/fixtures.py) ·
[Input SHA-256](../case-toml/fixture-sha256.txt) ·
[Reproduction](../case-toml/README.md)

| Exact input | 1,000 rows | 10,000 rows |
| --- | ---: | ---: |
| Array of tables (`[[rows]]`) | 230,450 B | 2,322,138 B |
| Equal values as inline tables (`rows = [{...}, ...]`) | 232,460 B | 2,342,148 B |
| Inline, one Unicode escape in only the last label | 232,465 B | 2,342,153 B |

The first canonical AoT record on disk is:

    version = "2026-12"
    [[rows]]
    value = 0.0
    label = "region-0-sensor-0"
    readings = []
    enabled = false
    id = 0

## Adopted locally: strict two-pass read

| Identical bytes | Old HOSQ | HOSQ two-pass | Glaze 9.1.0 |
| --- | ---: | ---: | ---: |
| AoT, 1,000 rows | 1.274 ms | **0.769 ms** | 0.862 ms |
| AoT, 10,000 rows | 13.092 ms | **8.004 ms** | 21.361 ms |

[Exact read source](../case-toml/read-two-pass.cpp) ·
[Raw observations](../case-toml/measurements/two-pass.csv)

Measured against `0332fea43cc9c1452f77db1aea6e149caee3c5d5`.
The adopted commit `e0b61585149f38dc9ff902d25be9f3d2f4a98fb8` has
identical blobs in `decoder.hh`, `toml/reader.hh` and the TOML tests as
timed snapshot `12b6e9d3943196a4250bbd9655d8e8b0ee791874`. The
integrated Nix package and format conformance checks passed.
Measurements use Apple Clang `-O3`, ARM64, interleaved runs; each
reported observation is the median of five timed batches. Table medians use
six observations per HOSQ variant, with Glaze from the new-HOSQ runs.

`ext::EntryInput<toml::Reader<N>>::prepare_document<T>` selects
the exact built-in typed pipeline and flat wire subset. It **first
validates the complete document** without building a node/event table,
then **replays it into ordinary typed dispatch**. The replay fuses
plain strings and integer arrays. Custom pipelines, unrecognized
structures, inline-table arrays and invalid lexical input still use
the established reader. Existing caller-owned objects are unchanged
on document syntax failure.

On the equal-value inline data, adopted HOSQ stays near 1.32 /
13.5 ms versus Glaze near 0.56 / 5.8 ms. The adopted optimization
does not make inline faster. The 10k AoT ratio is also affected by
Glaze 9.1.0's repeated growing assignment-index search in its AoT
implementation; it is not a general TOML speed ratio or evidence
that either library skips validation.

## Separate experiment: fresh result

These archived sources are benchmark support, **not a shipping API**.

| Same bytes within each sweep | Fresh HOSQ | Ordinary HOSQ | Glaze 9.1.0 |
| --- | ---: | ---: | ---: |
| AoT, 1k, initial fresh experiment | **0.304 ms** | 0.747 ms | 0.853 ms |
| AoT, 10k, initial fresh experiment | **3.303 ms** | 7.597 ms | 20.424 ms |
| Inline, 1k, initial inline experiment | **0.297 ms** | 1.307 ms | 0.555 ms |
| Inline, 10k, initial inline experiment | **3.136 ms** | 13.448 ms | 5.776 ms |
| Inline with one late escape, 1k, final experiment | **0.292 ms** | 1.264 ms | 0.557 ms |
| Inline with one late escape, 10k, final experiment | **3.201 ms** | 13.648 ms | 5.910 ms |

Ordinary HOSQ uses the strict two-pass AoT where eligible and the
usual index-based parser for inline. These are independent sweeps,
not the same runs as the adopted A/B table.

- `8b2b0e0`: pure fresh flat AoT into the actual result vector.
- `85fc899`: also inline rows, outer comments, full signed decimal
  widths, and multi-line integer arrays in inline records. Allows
  trailing commas in arrays, but not after inline table members.
- `39e95a7`: plain non-ASCII values via token-local UTF-8 checks and
  simple quoted keys that canonicalize with bare names.
- `9be6abf`: valid escapes retry only the affected string through
  the shared TOML string codec. For one escape in the last value,
  the earlier experiment's whole-document fallback took **1.573 /
  16.941 ms**, versus **0.292 / 3.201 ms** now. Ordinary ASCII
  inline stayed approximately **0.292 / 3.105 ms**, with less than
  1% change in that sweep.

[Historical source snapshots](../case-toml/previous/) ·
[Final benchmark](../case-toml/current/bench.cpp) ·
[Final private extension](../case-toml/current/include/hosq/toml/detail/fresh_flat_experiment.hh) ·
[Raw observations](../case-toml/measurements/)

A successful fast read constructs each row with `emplace_back` in the
actual result vector and writes its integer array and owned string to
their final fields. It uses no whole-document UTF-8 prescan, structure
index or second row vector. On failure it discards that invisible
result and uses the original decoder for exact diagnostics. This
preserves error precedence, offsets and path, though late failures can
cost both the attempted read and the full fallback. Escaped/dotted
keys, multiline strings and structural syntax outside the recognized
subset still fall back.

ASan/UBSan differential coverage: 3,867 documents in each of two
path modes, including the 709-case public TOML 1.0 corpus and 19
independent inline holdouts. The 12 schema-successful holdouts all
took the direct path; the other seven matched the original
diagnostics. [Holdout hashes](../case-toml/holdout-sha256.txt)
record the exact external input identity. The ad hoc holdout
generator is not included; the six canonical timing fixtures are
reproduced exactly from the checked-in recipe.

### Shipping boundary

Existing `parse`, `decode_document_into` and `decode_into` take a
caller-owned `T&`. The token Reader API also does not construct and
return a fresh owned typed result. Keep those entry points and their
existing strict two-pass/fallback behavior. A separate value-returning
`parse<R, T>(input)` (name not yet chosen) could opt into a TOML ext
that constructs and owns the result. The prototype requires
`ext::toml_experiment::assume_pure_fresh_schema<T>` and exact built-in
pipeline checks. Only audited library-owned tuple/spec and row types
could be considered for automatic eligibility. Arbitrary aggregates
can have observable defaults or moves, or pre-engaged once fields;
`Try` alone cannot establish purity. Allocation-failure timing can
also differ when a private result is provisionally allocated before
the malformed suffix is seen.

Before shipping, require exact typed and diagnostic equality with and
without paths, including late syntax vs. early type errors, duplicate
quoted/bare names, invalid UTF-8, escaped values, effect counters,
cross-compiler builds, public corpus/sanitizer runs, and independent
same-byte benchmarks beyond a single shape. See
[standalone gate](../case-toml/gates/fresh.cpp).

## Writer: improved, still slower than Glaze

| Same logical records | Old HOSQ | Tuned HOSQ | Glaze 9.1.0 |
| --- | ---: | ---: | ---: |
| 1,000 rows | 0.389–0.392 ms | 0.210–0.213 ms | **0.116–0.140 ms** |
| 10,000 rows | 3.76–3.82 ms | 2.07–2.09 ms | **1.17–1.42 ms** |

[HOSQ source](../case-toml/write-hosq.cpp) ·
[Glaze source](../case-toml/write-glaze.cpp) ·
[Raw observations](../case-toml/measurements/write.csv) ·
[Emitted SHA-256](../case-toml/writer-output-sha256.txt)

Commit `0332fea` (timed local writer `d3573d2`) batches signed
integer-array text and formats small decimal magnitudes with
a digit-pair table. HOSQ old/new output is byte-identical:
**238,462 / 2,402,150 B**. Glaze emits AoT, **231,195 / 2,329,613 B**.
The writer compares equal values, **not equal bytes**. Each writer
roundtrips and independent Python `tomllib` reads equal values.
The raw writer CSV's “0.00” read column means the read timing loop
was disabled, not that reading was instantaneous.
