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
HOSQ (Higher-Order Schema Query) lets an application use the same C++ type and field rules across wire formats. A reader interprets the bytes, while composable field pipelines select, convert, and store values. A pipeline’s signature can tell the decoder when it may try another candidate without saving the reader state. On an eight-element array this eliminated eight saves and restores. Median time fell from 174.5 to 41.9 ns for a reader that copies its nesting stack; a reader with a compact checkpoint took about 44 ns in both cases. We also compare four formats across array lengths and three JSON libraries across projections.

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

The literal `"station"` names a wire key. Renaming the C++ member leaves this contract intact. Each named field above tracks presence and owns its decoded value. The ordinary entry aggregate expects declaration order. A producer that can reorder keys calls for a schema with key dispatch. Both choices are visible in the schema, as are decisions such as retaining an owned string, borrowing its source bytes, or rejecting a duplicate.

HOSQ is a header-only C++20 library. The default CMake target enables the bundled `fast_float` number backend. Setting `CXX_HOSQ_USE_FAST_FLOAT=OFF` selects `std::from_chars`. The public interfaces and examples correspond to the source revision on the title page @hosq.

= Design
== Schema composition

“Higher-order” describes operations such as `decode::collect<P>`: its argument `P` is itself a decoding pipeline, which it runs for each element. Changing that argument can change whether the enclosing collection accepts an array. An `Elem<Decoder, Encoder>` binds two pipelines to one storage type. In a storing decoder, one step declares `storage_type<Input>`. Thus changing the operation that retains a value can change the result type without changing the reader. A matching decoder may also finish without storage. An `Entry<Key, Value>` pairs two elements. The key can have a decoder, storage, and an encoder of its own. A literal key has a specialization that keeps its spelling in the type. A MessagePack map can even use an object as a key when its key schema describes one. JSON object member names must be strings.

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
The pipe operator concatenates the steps into `Pipeline<auto... Fns>`. With an input, each invocation first tries `fn(input, ctx)` and then `fn(input)`. Without a payload it tries `fn(ctx)` and then `fn()`. Each chosen signature supplies the input type for the next step. A successful `MatchResult<T>` exposes its payload to that step, while retaining the possibility of rejection in the final pipeline type. Returning an ordinary `bool` produces data. Applying `match::predicate` turns a Boolean decision into candidate control flow.

== Following a candidate through a nested array
Apply `Choices` to `[[1,1],[1,2]]`. The outer aggregate tries its candidates for each inner array. The first pair passes both literal tests. The collector produces a vector and `store::assign` writes it to `ones`. In the second pair, the predicate rejects `2`. This rejection propagates out of `collect`, bypassing the assignment. The first candidate has already entered the array. The decoder restores its input position and the second candidate reads the complete pair. The two stored vectors at the end are `{1,1}` and `{1,2}`.

#figure(image("figures/whitepaper-rollback.svg", width: 100%, alt: "The Ones candidate rejects the second value. Restoring the array-open position lets Integers read both values."),
  caption: [Cursor trace for the second inner array. `Ones` can consume input and reject it. `Integers` consumes input with an ordinary terminal. `Ones` assigns only after collection succeeds, so rejection at 2 leaves its previous vector intact. The fallback stores the complete pair.]) <rollback-trace>

A malformed integer follows a different path. Once the reader records an error, dispatch ends and returns the original failure. This distinction allows a schema author to choose between “try another interpretation” and “this document violates the selected interpretation.” A consuming candidate that writes application state before it rejects leaves that write observable.

The same ownership issue applies to a hard error. If a program decodes directly into its live configuration, an earlier field may already have been assigned when a later field fails. A caller that needs all-or-nothing replacement can decode into a temporary and move it into place on success @hosq @collection.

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

The compile-time probe `callable_with_const_context` follows the call signatures from left to right with a const context and the payload produced at each step. An unavailable invocation makes the probe false. When it succeeds, the element actually invokes the const overload even if its caller supplied a mutable context. `Elem` exposes the result as `decoder_const_invokable`, and `Entry` exposes the corresponding key and value properties separately. This lets an extension express its reader-access requirement in the signature of its callable. A design using privileged `Mut<T>` and `Im<T>` wrappers would need to expose their construction or define how external steps obtain them. The existing C++ reference qualifiers already work at that boundary.

*Object traversal.*
Suppose an object candidate accepts the key `"n"` and its value matcher rejects `7`. The dispatcher has moved from the key to the value between the two calls. It must restore the *key* position for a fallback that decodes the key again, even when the value matcher only inspects its token. This traversal step explains why a rule based solely on the constness of the two user callables would miss a checkpoint. Rollback restores the parsing state captured by the reader and, when required, the initial token. Writes to field storage and effects in callbacks survive. A callback that needs atomic publication can place its write after the last rejecting step, as `Ones` does.

The named-key regression makes the distinction observable: the rejected candidate stores 99, and the fallback reads 7 from the restored input @try-tests.

= Implementation
== The format boundary

As @architecture illustrates, the reader and writer supply wire-specific operations to the same field schema. For $N$ formats and $M$ application schemas, a separate decoder for every pair would require $N times M$ definitions. HOSQ factors the common work into $N$ format adapters and $M$ schemas. This $N + M$ count describes authoring effort for operations the adapters share. The compiler still instantiates the combinations an application uses. Wire limitations still apply: a BSON document has a different root contract from a JSON value, and a MessagePack extension requires a representation in the target format before it can be transcoded.

*Reader and writer contracts.*
A reader state satisfies `ReaderStateConcept` when `state.rollback(state.checkpoint())` is well formed and returns `void`. The checkpoint type is inferred. `ReaderConcept` adds the input and state types, reset and token advance, access to the input and current token, and error reporting and retrieval. `WriterConcept` asks for output and buffer types, a buffer for a `WriteRequest`, a commit of the written length, and access to errors and output. A concept check establishes well-formed operations. Each codec still has to implement the semantics of the scalars its schemas use.

TOML illustrates the freedom this leaves a reader. A dotted assignment and a later table declaration can contribute to one logical object. The TOML reader builds a structural index to reconcile them before exposing tokens. The YAML reader prepares a sequence of events. Neither strategy requires constructing a general-purpose value DOM in the shared decoder. Memory use depends on the format and the chosen storage; a collected vector also grows with the number of selected values.

== Reconstructing a diagnostic path
Successful decodes carry no stack of path segments for diagnostics. On a failure with an offset, the document API can walk the original input with a separate reader, recovering key names, object member ordinals, and array indices. The schema and its callbacks run once. Malformed input may yield only a partial path, and an offset outside the document may yield none. The original error remains available in either case.

== Writer specialization
`ext::EncodePipeline<W,P>` lets a writer implement the whole stored-input operation when the input view is the identity and the replacement is well formed. For a vector of integers and the standard `encode::value` pipeline, `CompactWriter` enters the array once and emits digit sequences and separators in bulk. A different encoder or custom input view can require arbitrary user work; eligibility checks retain the generic invocation path. Record-array encoding also handles the case where the destination string aliases a member of the input.

= Dispatching literal keys with `meta::match` <key-lookup>

For an object whose keys may arrive in any order, the decoder can group alternatives with literal keys into a tuple of named handlers. The #src("include/hosq/meta_match.hh")[matcher] adapts key indexing from `gen740/meta_match` (revision `fbc01a0`). A hit selects a handler by index. A miss leaves other candidates available.

*Building the search.* The eight keys in our benchmark split four ways at the first byte: `c` for `count`, `e` for `enabled`, `r` for `ratio` and `region`, and `u` for four `user_` keys. In that last group, bytes 1 through 4 are identical in every candidate. The next branch therefore tests byte 5. A node with at most 16 distinct outgoing bytes tests the active bytes; wider nodes use a switch. The compiler builds this index from the ordered key spellings alone. Callers with different handler types can reuse it.

*Following one lookup.* For `user_name`, the runtime path tests `u` at byte 0 and `n` at byte 5. That selects one possible index. The leaf checks the full length and spelling before the handler can run. Thus `user_namex` takes the same two branches and fails at the leaf, while `user_age` drops out at byte 5. An absent branch can reject a key without comparing every spelling.

*Why JSON member names fit.* While reading `"user_name":42`, the #src("include/hosq/json/fast_reader.hh")[JSON reader] may still be looking for the end of the key. With plain literals, `match_terminated` checks the candidate spelling and closing quote together. A hit supplies both the handler index and the key length, so the reader can advance past the quote without a separate delimiter scan. With the end already known, ten complete-view lookups on the HOSQ eight-key fixture took 16.0 ns for the trie and 14.9 ns for linear search @harness.

*What does the upstream matcher achieve on field names?* The standalone `gen740/meta_match` benchmark uses ten names including `id`, `name`, `created_at`, and `updated_at`. Their ten distinct first bytes let a first-byte filter reject some unknown names immediately. For this set the upstream planner groups surviving candidates by known length, tests discriminating bytes within a group, and verifies the complete spelling. HOSQ uses the sequential trie described above so that it can also handle an unresolved key boundary.

#figure(tab(columns: (1fr, auto, auto, auto), align: (left, right, right, right),
  table.header([*JSON field lookup*], [*meta_match*], [*Linear*], [*Glaze hash*]),
  [All known, shuffled], [3.593], [3.639], [9.425],
  [Half known, shuffled], [3.177], [3.165], [6.429],
  [Unknown first byte], [0.688], [2.194], [0.698],
  [Changed final byte], [2.695], [2.219], [6.031],
  [Unregistered length], [1.597], [0.947], [2.060],
), caption: [Upstream `json_fields_10`, median CPU ns per lookup at revision `fbc01a0` @key-report. Each repetition processes batches of 30,600 prepared key views, including the loop and hit-handler work. Three interleaved repetitions on arm64 macOS, Clang 22.1.5, C++23, `-O3 -march=native`.]) <field-lookup>

For known names, upstream and linear search both took about 3.6 ns. An absent first byte favored upstream; a changed final byte favored the linear scan. In a separate #link("https://github.com/gen740/meta_match/blob/fbc01a0/artifacts/optimization/summary.md")[before/after experiment] using the same field names, the upstream header changes reduced all-hit time from 7.431 to 4.426 ns per lookup. Both experiments start with complete key views. The saving from discovering the closing quote in HOSQ remains unmeasured.

= Evaluation
== Questions and measurement protocol
We vary the length of the selected array to see how much work the format reader adds to a shared schema. We then hold the JSON input fixed and vary which fields must survive decoding. Finally, we change one candidate signature and repeat the experiment with two readers to determine when a saved checkpoint costs measurable time.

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
The wire protocol has a compile-time counterpart: a schema of $k$ fields specializes dispatch over $k$ handlers. An early implementation defined each handler lambda inside a function specialized on the entire field tuple. Debug information for every lambda consequently repeated types for the surrounding schema. Moving construction to an entry-specific helper and indexing a stable tuple decoupled the handler's type from its neighbors.

An earlier frozen-source comparison @compile-time compiled the same translation unit on arm64 macOS with GCC 16.2.0 and C++20. With `-O0 -g`, wall time fell from *118.65 s to 38.31 s* and object size from *1,956.04 MiB to 226.06 MiB*. GCC's symbol-output phase fell from 75.40 s to 8.70 s. With `-O3` and no debug information, time changed from 54.82 s to 52.59 s and the object from 1.19 MiB to 1.20 MiB. Each cell was measured once on a shared machine. Debug emission accounts for most of the observed saving.

For a linked-size reference at `827de53`, Apple Clang 21 compiled and linked the five-root workload below into an arm64 Mach-O library in 6.67 s. Its 1,065,536 bytes include linkage and symbols. We measured this build once.

```sh
clang++ -std=c++20 -O3 -DNDEBUG -DHOSQ_USE_FAST_FLOAT=1 \
  -Iinclude -dynamiclib bench/compile_time/decode_schema.cc \
  -o /tmp/libschema.dylib
```

== Scope of the results
Our HOSQ runtime fixtures reuse valid, warm, in-memory input on one arm64 host. Each repetition averages many iterations, and repetitions within one process share allocator and cache state. The ranges above describe run-to-run variation, not the distribution of individual request latencies. The benchmarks include output allocation where specified, but do not count bytes allocated or peak live memory. No timing here estimates the cost of recovering a diagnostic path on malformed input.

= Related work
Glaze @glaze maps C++ members by reflection and accepts explicit wire names through `glz::meta`. reflect-cpp @reflect supports reflected types and field validation across formats. Both suit existing domain types. In HOSQ each field specifies its own matching, duplicate, and ownership rules, so an ordinary aggregate needs an explicit schema.

Boost.Parser @boost composes parsers and synthesizes attributes. lexy @lexy combines grammar productions, value callbacks, and explicit branch points. HOSQ also derives results and alternative handling from composition, but begins at structured tokens. One array rule can accept integers from JSON, MessagePack, or TOML while the reader handles each format’s delimiters or lengths.

= Conclusion
#block(breakable: false)[
A HOSQ field carries its selection, conversion, and storage rules across formats. Its pipeline also tells the decoder whether it can reject an input and whether it needs mutable reader access. A const array predicate can reject in place. An object candidate that has already crossed from key to value must recover the key position before trying another interpretation. The same schema thus explains both when backtracking is avoidable and when correctness requires it.
]

#bibliography("whitepaper.bib", style: "ieee", title: [References])
