# MessagePack vs Glaze: reproduce the comparison

[Fixture generator](case-msgpack/fixtures.py) · [input SHA-256 manifest](case-msgpack/SHA256-INPUTS.tsv) · [same-wire readers](case-msgpack/read.cc) · [HOSQ writer](case-msgpack/write-hosq.cc) · [Glaze writer](case-msgpack/write-glaze.cc) · [validation probe](case-msgpack/validation.cc) · [full-error differential](case-msgpack/differential.cc) · [error-path timing](case-msgpack/error-benchmark.cc)

## What actually runs

**Read:** both libraries consume the *same bytes* into equivalent typed records, with handwritten HOSQ typed fields and `Try` for unordered input, and plain Glaze-reflected structs and its default `glz::read_msgpack`. Both outer rows and inner `readings` are dynamic vectors, not fixed-size arrays. Keys are shuffled separately for each record; they are not sorted or assumed to match declaration order. Each run resets the destination before decoding. Every field of every record is checked against an independently generated logical result before timing. There are 16 warmups, then the median of five equal batches, reported in µs per document.

**Write:** both libraries encode the same logical records in schema order into reusable pre-reserved strings. HOSQ clears its output and uses `hosq::encode_into` and `msgpack::Writer<>`; Glaze uses its public `glz::write_msgpack`. Each writer checks a same-library round trip, then the independent [Python verifier](case-msgpack/verify-writers.py) checks both bytesets decode to the same values. Their encoded files are **not** assumed byte-identical: e.g. the previously measured 1000-row variable case yielded 132,923 B (HOSQ) and 133,233 B (Glaze). Do not use either writer’s same-library readback times as the same-wire read comparison.

**Input:** top-level map `{"rows": [...], "version": "2026-12"}`. Each row contains integer `id=i`, boolean `enabled=(i%3!=0)`, double `value=(i%333)*0.125`, owned string `label="region-{i}-sensor-{i%17}"`, and `readings: vector<int32_t>`. The ordinary 1000/10000 fixtures match the common benchmark's files exactly (132,923 and 1,348,842 B respectively).

| Generator mode | Inner vector and integer distribution |
|---|---|
| `ordinary` | `i % 45` elements, `(i*31+j*97)%20001-10000` |
| `fixed` / `emptyvec` | Same vector type; always 16 / 0 elements respectively. The former is a generated reference control, not a fixed-array container. |
| `fixed-historical` | Exact archived shuffle with 16 elements per vector. Values −128 through −33 use nonminimal signed 16-bit wire markers. The original 1000-row file was 116,478 B. |
| `positive-fixint` / `fixint` | `i % 45`, non-negative fixint 0–127 / signed fixints −32–127 respectively |
| `mixed` | `i % 45`, deterministic 14-value cycle spanning fixints and wider markers |
| `random-fixint` / `random-mixed` | Independent deterministic 0–44 lengths, and signed fixints / mixed 1-, 2-, 3- and 5-byte wire encodings respectively |
| `random-prefix` | Independent lengths; first three values (or all values if shorter) are signed fixint, all later values use signed/unsigned 16-bit markers. Holdout for speculative prefix selection. |
| `random-wide` | Independent lengths; readings use signed/unsigned 32-bit markers, so all are five wire bytes per reading. |
| `short`, `ascii96`, `utf896` | Ordinary integers; label is one ASCII byte, 96 ASCII bytes, or 48 UTF-8 `é` characters (96 bytes). |

The deterministic cases use Python key shuffle seed **91241**, except for archived `fixed-historical`, whose shuffle seed is **1701**. The randomized holdouts use **65432789** for key order and separate SplitMix64 formulas for lengths and values. The C++ reader computes its expected data without parsing the generator’s output first.

## Commands

From the repository root, with a C++23 compiler, Glaze **9.1.0** headers, and Python `msgpack==1.1.2`:

```sh
case_dir="$PWD/bench/formats/glaze-review/case-msgpack"
repo="$PWD"
out=$(mktemp -d)
export GLAZE_INCLUDE=/path/to/glaze-9.1.0/include
python3 "$case_dir/fixtures.py" "$out/inputs" > "$out/input-sha.tsv"
diff -u "$case_dir/SHA256-INPUTS.tsv" "$out/input-sha.tsv"

cxx=${CXX:-clang++}
"$cxx" -std=c++23 -O3 -DNDEBUG -I"$repo/include" -I"$GLAZE_INCLUDE" "$case_dir/read.cc" -o "$out/read"
for side in hosq glaze; do
  "$out/read" 80 "$side" 1000 "$out/inputs/ordinary-1000.msgpack" ordinary
  "$out/read" 22 "$side" 10000 "$out/inputs/random-mixed-10000.msgpack" random-mixed
done
"$cxx" -std=c++23 -O3 -DNDEBUG -I"$repo/include" "$case_dir/write-hosq.cc" -o "$out/write-hosq"
"$cxx" -std=c++23 -O3 -DNDEBUG -I"$GLAZE_INCLUDE" "$case_dir/write-glaze.cc" -o "$out/write-glaze"
mkdir -p "$out/final-wire"
(cd "$out" && ./write-hosq 1000 vary && ./write-glaze 1000 vary)
python3 "$case_dir/verify-writers.py" "$out/final-wire/hosq.msgpack" "$out/final-wire/glaze.msgpack"

"$cxx" -std=c++23 -O2 -I"$repo/include" -I"$GLAZE_INCLUDE" "$case_dir/validation.cc" -o "$out/validation"
"$out/validation"
"$cxx" -std=c++23 -O1 -g -fsanitize=address,undefined -I"$repo/include" "$case_dir/differential.cc" -o "$out/differential"
"$out/differential" | shasum -a 256
"$cxx" -std=c++23 -O3 -DNDEBUG -I"$repo/include" "$case_dir/error-benchmark.cc" -o "$out/error-benchmark"
"$out/error-benchmark" "$out/inputs/random-wide-10000.msgpack" late 10
```

For order-balanced process repeats, run the same fixture in order HOSQ–Glaze–Glaze–HOSQ, then alternate the order for the next block. Record compiler, host load, and exact revisions. To compare HOSQ commits, build separate binaries with each checkout's include directory, not only separate invocations of one binary.

## Validation and measured scope

The standalone pinned-Glaze default probe observed:

| Specific malformed wire input | HOSQ | Glaze 9.1.0 default |
|---|---|---|
| Invalid UTF-8 in owned string | Reject | Accept |
| Duplicate known member | Reject | Accept |
| Truncated string | Reject | Reject |
| Unknown member | Reject | Reject |
| Trailing byte after document | Reject | Accept |
| Empty map in this schema | Accept | Accept |

These are observations for the supplied APIs/options and inputs, not universal library policies. HOSQ also retains integer tag/range/end/depth checks under its specialized int32 vector reader; successful prebounding merely removes redundant per-value end tests. Failed speculation replays generic decoding for the same diagnostic. The differential program exercises all 256 marker bytes at many positions, truncations, and member orders and prints decoded values plus code, byte offset, detail and full path. The scalar and direct experiments matched the baseline SHA-256 `96a15f178c82f88acca28784f44a8cae4ba407d962db099b88cdd20c60000fae` across 318,747 records.

Scalar `2983926` was the retained bounds proof. Direct construction `44bd059` (with later C++20 test compatibility follow-up) was tested separately: in an eight-block Apple ARM64 follow-up, relative to `e0b6158` the 10k median paired changes were ordinary **+0.47%**, deterministic mixed **+0.27%**, randomized mixed **+0.65%**, randomized wide **−0.21%**. Wide was stable; randomized mixed individual pairs varied from −2.36% to +3.77%, so this is near parity, not a general speedup or a proved 1% upper bound. The implementation constructs only safe fresh fields directly and transactionally preserves existing storage or replay behavior as needed.

The Astra-reviewed NEON three-fixint prefix was **rejected**: its shared-control-flow prototype made signed fixint 10k about 9% faster, but deterministic mixed 10k about 2% slower in all six pairs (1.35%–2.29%). Natural helper/peel and width-table alternatives also regressed mixed/ordinary inputs. Those experiments are not the repository comparator. No overall reader or writer victory is implied.
