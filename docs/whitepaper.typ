// Build from the repository root: typst compile docs/whitepaper.typ
#let title = "HOSQ: Higher-Order Schema Queries in C++20"
#let author = "gen740"
#set document(title: title, author: author, date: datetime(year: 2026, month: 12, day: 2), description: "Typed decoding, candidate selection, and the cost of reader checkpoints.")
#let ink = rgb("#182837")
#let accent = rgb("#245a64")
#let pale = rgb("#edf3f3")
#let rule = rgb("#b9c8ca")
#let lead(body) = block(sticky: true, body)
#let repo = "https://github.com/CLI20-dev/hosq/blob/827de539fa8f84c58805fcf951dd45e19e2f5b6d/"
#let src(path, body) = link(repo + path, body)
#let tab(..args) = {
  set text(size: 10pt)
  table(stroke: (x, y) => if y == 0 { (bottom: 0.7pt + accent) } else { (bottom: 0.3pt + rule) },
    inset: (x: 5pt, y: 3.5pt), fill: (_, y) => if y == 0 { pale }, ..args)
}
#set page(paper: "a4", margin: (top: 20mm, bottom: 20mm, x: 21mm),
  header: context if counter(page).get().first() > 1 {
    set text(size: 8.5pt, fill: accent)
    [HOSQ #h(1fr) Higher-Order Schema Queries in C++20]
    line(length: 100%, stroke: 0.4pt + rule)
  },
  footer: context align(right, text(size: 9pt, fill: accent, counter(page).display("1"))))
#set text(font: "Libertinus Serif", size: 11pt, fill: ink, lang: "en")
#set par(leading: 0.55em, spacing: 0.55em, justify: true)
#set heading(numbering: "1.")
#show heading.where(level: 1): set text(size: 16pt, fill: ink)
#show heading.where(level: 2): set text(size: 12.5pt, fill: ink)
#show link: set text(fill: accent)
#show bibliography: set par(justify: false, leading: 0.40em)
#show bibliography: set text(size: 10pt)
#show raw: set text(font: "DejaVu Sans Mono", size: 0.86em)
#show raw.where(block: true): it => block(width: 100%, breakable: false, inset: (x: 10pt, y: 7pt),
  fill: pale, stroke: (left: 1.4pt + accent), {
    set text(size: 10pt)
    set par(justify: false, leading: 0.45em)
    it
  })
#show figure.caption: set text(size: 9.6pt)
#set figure(gap: 5pt)

#align(center)[
  #set par(justify: false)
  #text(size: 19.5pt, weight: "bold", title) \
  #v(4pt)
  #text(size: 13pt, author) \
  Technical report · 2 December 2026 · HOSQ revision #src("README.md")[`827de53`]
]

#heading(level: 1, numbering: none, outlined: false)[Abstract]
HOSQ (Higher-Order Schema Query) lets an application use the same C++ type and field rules across wire formats. A reader interprets the bytes, while composable field pipelines select, convert, and store values. A pipeline’s signature can tell the decoder when it may try another candidate without saving the reader state. On an eight-element array this eliminated eight saves and restores. Median time fell from 174.5 to 41.9 ns for a reader that copies its nesting stack; a reader with a compact checkpoint took about 44 ns in both cases. The author used AI assistance for readers, writers, and their `ext::` specializations. We show how the generic pipeline, independent codecs, and rejection tests check those implementations before comparing their speed.

= Introduction
Consider sending the JSON record `{"station":42,"samples":[3,5]}` as MessagePack. JSON spells the station number as decimal digits, C++ holds it as an integer, and MessagePack encodes it in binary. @architecture shows how one schema serves both directions.

#figure(image("figures/whitepaper-architecture.svg", width: 100%, alt: "Decode flows from input bytes through a Reader and field decode pipelines to Reading. Encode flows back through field encode pipelines and a Writer to output bytes."),
  caption: [Follow the data rightward for decode and leftward for encode. An `Entry` describes a key and its value. Each `Elem` supplies a pair of pipelines. The decoder obtains tokens and scalars from the reader; the encoder gives the selected writer to the field’s encode pipeline. Format-specific implementations may fuse these operations.]) <architecture>

Each member names its wire key and supplies its field’s decoding and encoding rules.

```cpp
namespace t = hosq::types;

struct Reading {
  t::Int64<"station"> station;
  t::Array<"samples", t::value::Int64> samples;
};
```

#lead[The caller selects the two adapters. The local `reading` owns the values between calls.]

```cpp
using JsonReader = hosq::json::FastReader<>;

bool to_msgpack(std::string_view json, std::string& output) {
  Reading reading;
  auto error = hosq::decode_document_into<JsonReader>(reading, json);
  if (error) return false;

  hosq::msgpack::Writer writer{output};
  return hosq::encode_into(reading, writer);
}
```

Start with an empty output string. On success, read it back into another `Reading` by calling `decode_document_into<msgpack::Reader<>>` with that object and the output buffer. Both readers apply the same integer rule: the JSON string `"42"` and its MessagePack string equivalent both fail it.

The literal `"station"` binds the wire key independently of the C++ member name. These fields own their values and track presence. The ordinary aggregate expects declaration order; a producer that reorders members needs key dispatch.

HOSQ targets C++20. Its default number backend is the bundled `fast_float`; `CXX_HOSQ_USE_FAST_FLOAT=OFF` selects `std::from_chars` @hosq.

= Design
== Schema composition

A higher-order operation takes another pipeline as an argument. For example, `decode::collect<P>` applies `P` to each element. An `Elem<Decoder, Encoder>` binds the two directions to a storage type supplied by a storing step as `storage_type<Input>`. A matcher may finish without storage. An `Entry<Key, Value>` pairs two elements. Its key may be a literal or have pipelines and storage of its own. This lets MessagePack use an object as a map key; JSON requires string member names.

For example, the following two scalar pipelines differ by one step. Both decode an integer. The second accepts it only if it equals one. The examples below use names from `hosq`.

```cpp
constexpr auto integer = scan::scalar | decode::integer<int>;
constexpr auto one     = integer | match::literal<1>;
```

#lead[Pass either scalar pipeline to `collect` to apply it at every array position. Both resulting elements store a vector and use the same encoder.]

```cpp
template <auto item>
using Collected = Elem<
    scan::array | decode::collect<item> | store::assign,
    encode::value>;

using Ones     = Collected<one>;
using Integers = Collected<integer>;

struct Choices {
  Try<Ones> ones;
  Try<Integers> fallback;
};
```

*Pipeline invocation.*
The pipe operator concatenates steps into `Pipeline<auto... Fns>`. Given a payload, invocation tries `fn(input, ctx)` then `fn(input)`; without one it tries `fn(ctx)` then `fn()`. A successful `MatchResult<T>` passes its payload to the next step while preserving the possibility of rejection. An ordinary `bool` is data; `match::predicate` turns it into candidate control flow.

== Following a candidate through a nested array
Apply `Choices` to `[[1,1],[1,2]]`. The first inner array satisfies both literal tests, so `ones` stores `{1,1}`. In the second array, rejection at `2` propagates out of `collect` before assignment. The decoder restores the array-open position. The fallback then reads and stores the complete pair `{1,2}`.

#figure(image("figures/whitepaper-rollback.svg", width: 100%, alt: "The Ones candidate rejects the second value. Restoring the array-open position lets Integers read both values."),
  caption: [Cursor trace for the second inner array. `Ones` can consume input and reject it. `Integers` consumes input with an ordinary terminal. `Ones` assigns only after collection succeeds, so rejection at 2 leaves its previous vector intact. The fallback stores the complete pair.]) <rollback-trace>

A malformed integer records a hard error and ends dispatch. Neither hard errors nor soft rejections undo prior writes to application state. For all-or-nothing configuration updates, decode into a temporary and move it into place on success @hosq @collection.

== Checkpoint selection

For an array of alternatives, two questions determine the branch the decoder instantiates. Can the pipeline run on a const context for this reader and try phase? Can it return a soft mismatch? Only a candidate that needs mutable access and can reject needs an input checkpoint in this dispatch loop.

#figure(tab(columns: (1.05fr, 1.03fr, 1.9fr),
  table.header([*Context accepted*], [*Terminal result*], [*Array candidate on entry*]),
  [Const], [`MatchResult`], [Invoke directly. On soft rejection, continue at this token.],
  [Mutable only], [`MatchResult`], [Save reader state and token. Restore on soft rejection.],
  [Either], [`void`], [Invoke directly. A reported error ends dispatch.]),
  caption: [Checkpoint decisions for an all-`Try` element tuple. The object dispatcher also accounts for its own move from key to value.])

*Const propagation.*
`DecodeContextBase` supplies mutable and const overloads of `reader()` and `reader_state()`. Through a const context, callers see `const R&` and `const R::state_type&`. Advancing a reader through the ordinary mutable traversal interface therefore requires a mutable context. The destination has a deliberately different interface: `DecodeContext<T,R>::value() const` returns `T&`. A step may assign the destination while observing the current token. A reader may also cache a scalar length or record a sticky error during const access.

The probe `callable_with_const_context` traces the payload and invocation at each step using a const context. If every call is valid, `Elem` invokes the const overload and exposes `decoder_const_invokable`. `Entry` reports key and value properties separately. An extension declares its access requirements in its C++ signature. Privileged `Mut<T>` and `Im<T>` wrappers would require a separate access protocol for external steps.

*Object traversal.*
An object candidate can accept key `"n"` and reject value `7`. The dispatcher itself moved from key to value, so it must restore the key for the fallback even if both matchers only inspect their tokens. Rollback covers the reader state and, when needed, the initial token. In the regression test, a write of 99 by the rejected candidate survives while the fallback reads 7 from the restored input @try-tests.

= Implementation
== The format boundary

For $N$ formats and $M$ schemas, @architecture replaces $N times M$ separately authored decoders with $N$ adapters and $M$ schemas for their common operations. The compiler still specializes each combination used. BSON imposes a root contract, and transcoding a MessagePack extension requires a representation in the destination format.

*Reader and writer contracts.*
`ReaderStateConcept` requires `state.rollback(state.checkpoint())` to return `void`; the checkpoint type is inferred. `ReaderConcept` adds input and state types, reset, token traversal, input access, and error reporting. `WriterConcept` asks for output and buffer types, a buffer for a `WriteRequest`, a commit of its written length, and output and error access. Codec tests establish the semantics of these operations.

TOML builds a structural index during reset because dotted assignments and later table declarations can extend one object. YAML prepares a sequence of events. Both feed the shared decoder without requiring a general-purpose value DOM. A collected vector still grows with the number of selected values.

== Reconstructing a diagnostic path
When an error has an offset, the document API can replay the input with a separate reader to recover keys and indices. Successful decodes need no diagnostic path stack. Replay never reruns schema callbacks; malformed or out-of-range offsets may yield a partial or empty path.

== Writer specialization
`ext::EncodePipeline<W,P>` lets a writer implement the whole stored-input operation when the input view is the identity and the replacement is well formed. For a vector of integers and the standard `encode::value` pipeline, `CompactWriter` enters the array once and emits digit sequences and separators in bulk. A different encoder or custom input view can require arbitrary user work; eligibility checks retain the generic invocation path. Record-array encoding also handles the case where the destination string aliases a member of the input.

= Dispatching literal keys with `meta::match` <key-lookup>

When object members arrive out of order, HOSQ can dispatch literal keys to named handlers. Its #src("include/hosq/meta_match.hh")[matcher] adapts key indexing from `gen740/meta_match` (revision `fbc01a0`).

*What the compiler sees.* With three registered keys, the decision tree can be written by hand. The return value is the handler index; −1 means no match.

```cpp
int key_index(std::string_view s) {
  if (s.size() != 3) return -1;
  switch (s[0]) {
    case 'a':
      switch (s[2]) {
        case 'c': return s == "abc" ? 0 : -1;
        case 'd': return s == "abd" ? 1 : -1;
      }
      break;
    case 'x': return s == "xyz" ? 2 : -1;
  }
  return -1;
}
```

Under `a`, byte 1 is common to both candidates, so byte 2 selects the leaf. Full equality rejects `axc`. HOSQ derives split positions at compile time and emits comparisons at small nodes or a switch at wide ones. On arm64, Apple Clang 21 (`-O3`) compiled the HOSQ example into branches on bytes 0 and 2, two-byte and one-byte loads for leaf equality, and three inlined handlers. The accompanying probe checks all $256^3$ three-byte inputs against linear equality.

*Why construction always succeeds.* Distinct byte strings eventually differ in a byte (`abc` versus `abd`) or reach the end of one key (`ab` versus `abc`). Either split shrinks every child’s candidate set. This constructs a trie for every finite set of distinct keys. A perfect hash also exists for every such set, but a generator’s chosen hash family can fail to separate the keys.

*A three-field counterexample.* Give a C++ aggregate the members `field_A`, `field_a`, and `other_A`. All three names are seven bytes long. No single byte position distinguishes all three. The first two also share their first four bytes and collide for all 128 seeds in Glaze 8.3.0’s #link("https://github.com/stephenberry/glaze/blob/dce5e0f7ec572725ec369a0bc59a00eeb2270a9a/include/glaze/core/reflect.hpp#L2229-L2269")[full-key hash]. On 8.3.0 and #link("https://github.com/stephenberry/glaze/blob/43b175e7446862b84ed07b2e5f5138433777680e/include/glaze/json/read.hpp#L449")[9.1.0], Apple Clang 21 reports that instantiating `glz::read_json` triggers the #link("https://github.com/stephenberry/glaze/blob/dce5e0f7ec572725ec369a0bc59a00eeb2270a9a/include/glaze/json/read.hpp#L443")[static assertion] `invalid hash algorithm`. Rename `field_a` to `field_b` and Glaze reads the record. HOSQ reads the original names: byte 0 separates `other_A`, and byte 6 separates `A` from `a`.

*Why JSON member names fit.* For `"user_name":42`, the #src("include/hosq/json/fast_reader.hh")[reader] can check a plain literal and its closing quote together. A hit gives both the handler index and the key length, saving a separate delimiter scan. With a known key length, ten lookups on HOSQ’s eight-key fixture took 16.0 ns for the trie and 14.9 ns for linear search @harness.

*Upstream measurements.* The standalone benchmark uses ten field names including `id`, `name`, and `updated_at`. For these complete key views, the upstream planner filters by first byte, groups by length, tests distinguishing bytes, and verifies the spelling. HOSQ’s sequential trie also works when the reader has yet to find the closing quote.

#figure(tab(columns: (1fr, auto, auto, auto), align: (left, right, right, right),
  table.header([*JSON field lookup*], [*meta_match*], [*Linear*], [*Glaze hash*]),
  [All known, shuffled], [3.593], [3.639], [9.425],
  [Half known, shuffled], [3.177], [3.165], [6.429],
  [Unknown first byte], [0.688], [2.194], [0.698],
  [Changed final byte], [2.695], [2.219], [6.031],
  [Unregistered length], [1.597], [0.947], [2.060],
), caption: [Upstream `json_fields_10`, median CPU ns per lookup at revision `fbc01a0` @key-report. Each repetition processes batches of 30,600 prepared key views, including the loop and hit-handler work. Three interleaved repetitions on arm64 macOS, Clang 22.1.5, C++23, `-O3 -march=native`.]) <field-lookup>

For known names, upstream and linear search both took about 3.6 ns. An absent first byte favored upstream; a changed final byte favored the linear scan. In a separate #link("https://github.com/gen740/meta_match/blob/fbc01a0/artifacts/optimization/summary.md")[before/after experiment] using the same field names, the upstream header changes reduced all-hit time from 7.431 to 4.426 ns per lookup. Both experiments start with complete key views. The saving from discovering the closing quote in HOSQ remains unmeasured.

= Validating AI-assisted codec implementations <validation>

The author used AI assistance to implement format readers, writers, and their `ext::` specializations. Each has an observable contract. A reader consumes bytes and exposes tokens, values, and errors. A writer emits bytes another implementation can decode. A specialization must also preserve what the generic pipeline would have done, including which callbacks ran and where traversal resumes.

*Does the shortcut preserve the pipeline?* The #src("tests/json/test_reader_view_specialization.cc")[reader tests] run specialized and ordinary decoding on every prefix of selected JSON members. Even when both return the same integer, they must agree on cursor position, token span, nesting stack, grammar state, and error code, offset, and detail. A user-defined number extension returns the sentinel 77: reading the ordinary number instead exposes a fast path that bypassed the extension. For the writer, a seeded comparison checked bytes and diagnostics against the earlier implementation on 32,000 sequences, including invalid UTF-8 and incomplete writes @fast-reader.

*Who decides which key is right?* The #src("tests/test_meta_match.cc")[matcher tests] use a linear scan for exact equality as the oracle. They try prefixes, extensions, embedded NULs, and byte mutations, checking the selected handler and call count. For quote-terminated input they also check the committed key length. A missing closing quote must leave the handler uncalled. This exercises the leaf equality check in the example above even if the compiler changes the branch sequence.

*Can another codec read the result?* #link("https://github.com/CLI20-dev/hosq/pull/37")[PR 37] adds a seven-format matrix. A fixture supplies a schema and expected value. A reference encoder produces input bytes, HOSQ reads them into the generated C++ type and writes them back, and a reference decoder reads the result for a recursive value comparison. A Boolean where an integer was expected fails even though Python equates `True` with 1. Schema-invalid cases start from legal wire data of the wrong type; wire-invalid cases start from malformed bytes. Only the runner’s explicit parse-rejection exit code counts as a successful rejection.

We rebuilt the runner from #link("https://github.com/CLI20-dev/hosq/tree/680891dc1fddde5ea7dba3a740631e63c6f8bb1a/conformance")[PR revision `680891d`]. The matrix passed 405 eligible round trips, skipped 71 format/reference capability mismatches, and rejected 42 schema-invalid and 34 wire-invalid cases. One #link("https://github.com/CLI20-dev/hosq/blob/680891dc1fddde5ea7dba3a740631e63c6f8bb1a/tests/json/test_reader_joined_entry.cc")[regression] illustrates the boundary: the JSON key `"\u0069d"` spells `id`. If the literal-byte shortcut misses, the reader must still deliver the field to the `id` handler. These conformance results describe the PR revision; performance measurements below identify their own revisions.

= Evaluation
== Questions and measurement protocol
We vary array length across formats, projection width on fixed JSON input, and the mutability of a rejecting candidate on two readers.

The format and pipeline experiments use revision `827de53` on an Apple M3 Max (arm64) running macOS 27.2.1. We compiled with Apple Clang 21.0.0, C++20, `-O3 -DNDEBUG`, and bundled fast_float. All tables report median CPU time. For the new array-length and checkpoint sweeps we ran two processes, each with five randomly interleaved repetitions per case and a 0.1 s minimum in Google Benchmark 1.9.4 @sweep. The earlier lookup and writer probes used seven repetitions with the same minimum; the generic writer ran in its own process @harness. The benchmark ran without CPU affinity.

== One schema, four encodings
Each writer encodes the same `Sample` record before timing. Its `id` is 42, its `name` is `"detector"`, and its `values` vector contains 0, 8, 128, or 2,048 signed integers. The vector cycles through 0 to 127. Repeating that cycle keeps the mix of integer widths constant between the two largest inputs. Each reader must reproduce every field before timing begins. A timed iteration reads the entire warm document into fresh owned storage and destroys the result.

#let sweep = csv("benchmarks/whitepaper-scaling-2026-12-02.csv", row-type: dictionary)
#let samples(key) = {
  let rows = sweep.filter(r => r.case == key)
  assert(rows.len() == 10)
  rows.map(r => float(r.cpu_ns)).sorted()
}
#let median10(times) = (times.at(4) + times.at(5)) / 2
#let time-bar(us) = box(width: 22mm, height: 5pt, rect(width: us / 100 * 22mm, height: 5pt, fill: accent, stroke: none))
#let size-row(format) = {
  let times = (0, 8, 128, 2048).map(n => median10(samples("Decode/" + format + "/" + str(n))) / 1000)
  let key = "Decode/" + format + "/128"
  let bytes = int(sweep.find(r => r.case == key).bytes_per_document)
  (format, ..times.map(t => str(calc.round(t, digits: 3))), time-bar(times.last()),
   str(bytes), str(calc.round(bytes / times.at(2) * 1e6 / calc.pow(2,20), digits: 1)))
}
#figure(tab(columns: (1fr, auto, auto, auto, auto, auto, auto, auto), align: (left, right, right, right, right, left, right, right),
  table.header([*Reader*], [*0*], [*8*], [*128*], [*2,048*], [*0–100 µs*], [*Bytes¹*], [*MiB/s¹*]),
  ..size-row("JSON"), ..size-row("MessagePack"), ..size-row("BSON"), ..size-row("TOML")),
  caption: [CPU µs per document by number of integers; bars show the 2,048-element column. ¹Wire bytes and throughput for the 128-element record. Each cell summarizes ten timings of the same HOSQ field definitions @sweep.]) <scaling>

At zero elements, the readers still process the object, its two scalar fields, and an empty array. JSON took 0.020 µs and TOML took 0.544 µs. At 128 elements, MessagePack used 157 bytes against JSON's 440, but JSON decoded in roughly half the time. The JSON reader recognizes the standard integer-element pipeline and can append directly from the input to the vector. BSON must interpret keyed array entries; TOML constructs its structural index during reset. The experiment times all of this work together.

Between 128 and 2,048 integers the extra CPU time per additional value was 4.2 ns for JSON, 8.4 ns for MessagePack, 22.5 ns for BSON, and 46.6 ns for TOML. These differences of medians include vector growth and destruction. They describe the larger repeated cycle in this fixture; changing to long strings, wide integers, or nested objects would exercise different codec paths.

== End-to-end JSON comparison
Each benchmark reads a compact JSON array of 2,048 records, computes a checksum over the requested values, and destroys the output. We rebuilt the repository's comparison executables for this report with the pinned Nix Release toolchain (Clang 21.1.8, C++23, Google Benchmark 1.9.4) on the same M3 Max. Each case ran in two processes, five repetitions per library per process, at least 0.1 s each. We reversed case order on the second pass and randomly interleaved libraries within each process @comparison.

#let trials = csv("benchmarks/whitepaper-json-2026-12-02.csv", row-type: dictionary)
#let timing-row(name, key) = {
  let cells = ("HOSQ", "Glaze", "yyjson").map(lib => {
    let times = trials.filter(r => r.case == key and r.library == lib).map(r => float(r.cpu_us_per_document)).sorted()
    if times.len() == 0 { return [—] }
    assert(times.len() == 10)
    let median = (times.at(4) + times.at(5)) / 2
    let tenths = calc.round(median * 10)
    [#calc.div-euclid(tenths, 10).#calc.rem(tenths, 10)]
  })
  (name, ..cells)
}
#figure(tab(columns: (1fr, auto, auto, auto), align: (left, right, right, right),
  table.header([*Requested values and key order*], [*HOSQ*], [*Glaze*], [*yyjson*]),
  ..timing-row([ID only, fixed], "id_only"),
  ..timing-row([Five fields, fixed], "partial_fields"),
  ..timing-row([Five fields, shuffled], "partial_fields_randomize"),
  ..timing-row([All fields, fixed], "all_fields"),
  ..timing-row([All fields, shuffled], "all_fields_randomize"),
  ..timing-row([Same owning record type, fixed], "typed_owned")),
  caption: [This report. Median CPU µs per document (ten measurements). HOSQ `827de53`, Glaze 8.3.0, yyjson 0.12.0. For unselected values HOSQ skips structure, Glaze validates the skipped input, and yyjson builds the full DOM. The owning-output case has no Glaze implementation @comparison.]) <projection-table>

On the ID-only projection HOSQ skips the nested payload. On the five-field projection it also reads the name, count, ratio, and Boolean flag. For the first five rows HOSQ and Glaze build typed records and borrow the names when selected. yyjson reads fields from its DOM. Glaze's mutable-buffer padding and restoration are timed. The last row changes the output contract: both implementations produce the same owned strings and vectors. The times move closer together there. Each case verifies checksums before timing; equivalent results on this valid fixture establish neither equivalent validation nor equivalent memory use.

*How much work does projection avoid?* Reading all fields in fixed order took HOSQ 189.4 µs; reading only the ID took 109.7 µs, a 42% reduction. yyjson changed from 253.7 to 227.0 µs (11%). It builds the complete tree in both cases, so projection chiefly changes what the consumer visits afterward. Glaze measured 253.0 and 257.0 µs respectively. A smaller requested result did not predict a lower decode time for every implementation.

*What happens when both outputs must outlive the input?* In the owning case, HOSQ builds the target record as it reads. yyjson parses once, reserves vectors using DOM array lengths, and copies the names and values into the same target type. HOSQ's time advantage over yyjson narrowed from 52% for ID-only to 7% here. The two process medians separately gave 8.1% and 6.5% reductions for owned output. The owning and borrowed cases also differ in schema and traversal; subtracting the rows would confound those changes with string-copy costs.

== Why key order affects the decoder
An earlier experiment varied the implementation while holding the five-field projection fixed @fast-reader. The intermediate build combined integer-conversion and structural-skip changes. The third build also tried the next declared key directly against the input bytes. For the compact member `"id":`, an arm64 assembly probe showed a four-byte load and a one-byte load. A match advances to the value; a miss incurs the probe and still needs ordinary dispatch. In a separate 28-pair randomized comparison of the last two builds, the probe reduced time by a median 20.4% on fixed-order input and increased it by 7.1% on shuffled input. The first change combines several optimizations; the last change isolates the ordered-key probe.

#figure(image("benchmarks/whitepaper-key-order.svg", width: 94%),
  caption: [Archived HOSQ ablation @fast-reader, starting at `575abf0`. Each point is median CPU µs per 2,048-record compact document, ten samples. The final probe reduced fixed-order time (299.4 to 237.9 µs) and increased shuffled-order time (371.0 to 391.6 µs). These are earlier builds, measured separately from @projection-table.])

== Controlled comparisons
*Checkpoint elision.*
Each of eight array elements reaches a first candidate that always rejects, then a second that always accepts. The rejector either accepts a const context or requires a mutable one. Both return the same Boolean without moving the cursor. A counting `SimpleReader` establishes that the mutable version invokes eight saves and eight restores, and the const version invokes zero of each in every repetition. We timed the same candidates on both production readers with those counters removed.

#let ck(reader, form) = median10(samples("Checkpoints/" + reader + "/" + form))
#figure(tab(columns: (1fr, auto, auto), align: (left, right, right),
  table.header([*Reader (uninstrumented)*], [*Mutable-only rejector*], [*Const-capable rejector*]),
  [SimpleReader], str(calc.round(ck("Simple", "mutable"), digits: 1)), str(calc.round(ck("Simple", "const"), digits: 1)),
  [FastReader], str(calc.round(ck("Fast", "mutable"), digits: 1)), str(calc.round(ck("Fast", "const"), digits: 1))),
  caption: [Median CPU ns per eight-element array, ten repetitions per cell @sweep. Timing includes reader reset, traversal, candidate dispatch, and completion. Reader state is reused across iterations.])

A `SimpleReader` checkpoint copies the nesting vector and current token. Eliding it reduced median time by 76%. A `FastReader` checkpoint saves a pointer, stack size, and grammar state; the dispatcher can restore the initial token separately if the candidate left it. Its two medians differed by 0.7 ns and the observed ranges overlapped (44.1–44.8 ns mutable, 43.2–48.8 ns const). This probe supports a runtime benefit for the vector-copying reader. For the compact checkpoint, the clearest result is the difference in the operations requested by the decoder.

*Encoder replacement.*
The writer probe emits the values 0 through 2,047 into a fresh JSON string. The default specialization took *3.34 µs* per array. An empty specialization for the exact same writer and pipeline selects generic invocation and took *22.00 µs*. Both builds check their complete output against independently formatted bytes before timing. This isolates access to the replacement on one integral workload; floating-point formatting and string escaping exercise different code.

== Compilation time and binary size
Dispatch over $k$ fields once defined each handler inside a function specialized on the entire field tuple. Every handler’s debug information repeated the surrounding schema. Moving construction to an entry-specific helper and indexing a stable tuple removed that dependency.

An earlier frozen-source comparison @compile-time compiled the same translation unit on arm64 macOS with GCC 16.2.0 and C++20. With `-O0 -g`, wall time fell from *118.65 s to 38.31 s* and object size from *1,956.04 MiB to 226.06 MiB*. GCC's symbol-output phase fell from 75.40 s to 8.70 s. With `-O3` and no debug information, time changed from 54.82 s to 52.59 s and the object from 1.19 MiB to 1.20 MiB. Each cell was measured once on a shared machine. Debug emission accounts for most of the observed saving.

For a linked-size reference at `827de53`, Apple Clang 21 compiled and linked the five-root workload below into an arm64 Mach-O library in 6.67 s. Its 1,065,536 bytes include linkage and symbols. We measured this build once.

```sh
clang++ -std=c++20 -O3 -DNDEBUG -DHOSQ_USE_FAST_FLOAT=1 \
  -Iinclude -dynamiclib bench/compile_time/decode_schema.cc \
  -o /tmp/libschema.dylib
```

== Scope of the results
All HOSQ timings use valid, warm inputs on one arm64 host. Repetitions share allocator and cache state within a process. Their ranges describe variation across runs. Peak live memory, individual request latencies, and diagnostic replay on malformed input remain unmeasured.

= Related work
Glaze @glaze maps C++ members by reflection and accepts explicit wire names through `glz::meta`. reflect-cpp @reflect supports reflected types and field validation across formats. Both suit existing domain types. In HOSQ each field specifies its own matching, duplicate, and ownership rules, so an ordinary aggregate needs an explicit schema.

Boost.Parser @boost composes parsers and synthesizes attributes. lexy @lexy combines grammar productions, value callbacks, and explicit branch points. HOSQ also derives results and alternative handling from composition, but begins at structured tokens. One array rule can accept integers from JSON, MessagePack, or TOML while the reader handles each format’s delimiters or lengths.

= Conclusion
#block(breakable: false)[
A HOSQ field carries its selection, conversion, and storage rules across formats. Its pipeline also tells the decoder whether it can reject an input and whether it needs mutable reader access. A const array predicate can reject in place. An object candidate that has already crossed from key to value must recover the key position before trying another interpretation. For the AI-assisted codecs, that separation also provides a reference behavior: the optimized path can be checked against the generic pipeline and its output against another implementation.
]

#bibliography("whitepaper.bib", style: "ieee", title: [References])
