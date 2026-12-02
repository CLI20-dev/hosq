// Build from the repository root: typst compile docs/whitepaper.typ
#let title = "HOSQ: Higher-Order Schema Queries in C++20"
#let author = "gen740"
#set document(title: title, author: author, date: datetime(year: 2026, month: 12, day: 2), description: "Typed decoding, candidate selection, and the cost of reader checkpoints.")
#let ink = rgb("#182837")
#let accent = rgb("#245a64")
#let pale = rgb("#edf3f3")
#let rule = rgb("#b9c8ca")
#let repo = "https://github.com/CLI20-dev/hosq/blob/827de539fa8f84c58805fcf951dd45e19e2f5b6d/"
#let src(path, body) = link(repo + path, body)
#let tab(..args) = {
  set text(size: 10pt)
  table(stroke: (x, y) => if y == 0 { (bottom: 0.7pt + accent) } else { (bottom: 0.3pt + rule) },
    inset: (x: 5pt, y: 5pt), fill: (_, y) => if y == 0 { pale }, ..args)
}
#set page(paper: "a4", margin: (top: 23mm, bottom: 23mm, x: 25mm),
  header: context if counter(page).get().first() > 1 {
    set text(size: 8.5pt, fill: accent)
    [HOSQ #h(1fr) Higher-Order Schema Queries in C++20]
    line(length: 100%, stroke: 0.4pt + rule)
  },
  footer: context align(right, text(size: 9pt, fill: accent, counter(page).display("1"))))
#set text(font: "Libertinus Serif", size: 11.5pt, fill: ink, lang: "en")
#set par(leading: 0.62em, spacing: 0.68em, justify: true)
#set heading(numbering: "1.")
#show heading.where(level: 1): set text(size: 16pt, fill: ink)
#show heading.where(level: 2): set text(size: 12.5pt, fill: ink)
#show link: set text(fill: accent)
#show bibliography: set par(justify: false)
#show raw: set text(font: "DejaVu Sans Mono", size: 0.86em)
#show raw.where(block: true): it => block(width: 100%, inset: 9pt, fill: pale, radius: 2pt, it)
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
HOSQ (Higher-Order Schema Query) lets a C++ application use one type and one set of decoding rules across wire formats. A reader interprets the bytes of a JSON number or a MessagePack integer; a shared field definition decides whether to accept that value and where to store it. Those rules can themselves take other rules as arguments. We show how a match inside an array changes which parts of a decoder can reject input and when the reader must save its position. In an instrumented JSON reader that rejected the first candidate on each of eight elements, accepting a const context eliminated eight saves and restores. Experiments measure four encodings of the same record and compare HOSQ, Glaze, and yyjson on 2,048-record JSON projections.

= Introduction
A change of wire format should not require an application to express the same field rules a second time. For a small example, consider a station identifier and a sequence of samples. JSON spells them as text. MessagePack has integer tags and a length-prefixed array. In either case the application wants a signed 64-bit identifier and a vector of signed 64-bit samples. The following schema states that contract once.

```cpp
namespace t = hosq::types;
struct Reading {
  t::Int64<"station"> station;
  t::Array<"samples", t::value::Int64> samples;
};
```

```cpp
constexpr std::string_view packet =
    "\x82\xa7" "station" "\x2a\xa7" "samples" "\x92\x03\x05";
Reading json, packed;
auto a = hosq::decode_document_into<hosq::json::FastReader<>>(
    json, R"({"station":42,"samples":[3,5]})");
auto b = hosq::decode_document_into<hosq::msgpack::Reader<>>(
    packed, packet);
assert(!a && !b);
assert(json.station->value() == 42 && *json.station == *packed.station);
assert(json.samples->value().at(1) == 5 && *json.samples == *packed.samples);
```

The first byte of `packet` (hex 82) introduces a MessagePack map with two members. The final three bytes (92 03 05) encode the two samples. Both calls use `Reading`, including its names, integer bounds, and storage policy. A string containing `"42"` would fail the integer rule in either format. The schema can also select a subset of an object: a consumer interested only in the identifier can supply a catch-all entry that skips unselected values.

The literal `"station"` names a wire key. Renaming the C++ member leaves this contract intact. Each named field above tracks presence and owns its decoded value. The ordinary entry aggregate expects declaration order. A producer that can reorder keys calls for a schema with key dispatch. Both choices are visible in the schema, as are decisions such as retaining an owned string, borrowing its source bytes, or rejecting a duplicate.

HOSQ is a header-only C++20 library. The default CMake target enables the bundled `fast_float` number backend. Setting `CXX_HOSQ_USE_FAST_FLOAT=OFF` selects `std::from_chars`. The public interfaces and examples correspond to the source revision on the title page @hosq.

= Design
== Schema composition

“Higher-order” describes operations such as `decode::collect<P>`: its argument `P` is itself a decoding pipeline, which it runs for each element. Changing that argument can change whether the enclosing collection accepts an array. An `Elem<Decoder, Encoder>` binds two pipelines to one storage type. In a storing decoder, one step declares `storage_type<Input>`. Thus changing the operation that retains a value can change the result type without changing the reader. A matching decoder may also finish without storage. An `Entry<Key, Value>` pairs two elements. The key can have a decoder, storage, and an encoder of its own. A literal key has a specialization that keeps its spelling in the type. A MessagePack map can even use an object as a key when its key schema describes one. JSON object member names must be strings.

*Pipeline invocation.*
The pipe operator concatenates the steps into `Pipeline<auto... Fns>`. With an input, each invocation first tries `fn(input, ctx)` and then `fn(input)`. Without a payload it tries `fn(ctx)` and then `fn()`. Each chosen signature supplies the input type for the next step. A successful `MatchResult<T>` exposes its payload to that step, while retaining the possibility of rejection in the final pipeline type. Returning an ordinary `bool` produces data. Applying `match::predicate` turns a Boolean decision into candidate control flow.

```cpp
using namespace hosq;
using Ones = Elem<
    scan::array
    | decode::collect<scan::scalar | decode::integer<int>
                                   | match::literal<1>>
    | store::assign,
    encode::value>;
using Integers = Elem<
    scan::array | decode::collect<scan::scalar | decode::integer<int>>
                | store::assign,
    encode::value>;
struct Choices { Try<Ones> ones; Try<Integers> fallback; };
```

== Following a candidate through a nested array
Apply `Choices` to `[[1,1],[1,2]]`. The outer aggregate tries its candidates for each inner array. The first pair passes both literal tests. The collector produces a vector and `store::assign` writes it to `ones`. In the second pair, the predicate rejects `2`. This rejection propagates out of `collect`, bypassing the assignment. The first candidate has already entered the array. The decoder restores its input position and the second candidate reads the complete pair. The two stored vectors at the end are `{1,1}` and `{1,2}`.

```cpp
Choices choices;
auto error = decode_document_into<json::SimpleReader>(
    choices, "[[1,1],[1,2]]");
assert(!error);
assert((*choices.ones == std::vector<int>{1, 1}));
assert((*choices.fallback == std::vector<int>{1, 2}));
```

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

#figure(block(width: 100%, fill: pale, inset: 9pt, align(center)[
  *Application schemas* · `Reading`, `Choices`, projections \
  ↕ \
  *Shared traversal* · `Elem`, `Entry`, pipelines, candidate dispatch \
  ↕ \
  *Format operations* · tokens, scalar codecs, checkpoints, output buffers \
  ↕ \
  JSON · MessagePack · BSON · CBOR · FlexBuffers · TOML · YAML
]), kind: image, caption: [Schema traversal meets the format implementation at a small set of operations. Scalar conversion and format-specific acceleration can extend that boundary.])

For $N$ formats and $M$ application schemas, a separate decoder for every pair would require $N times M$ definitions. HOSQ factors the common work into $N$ format adapters and $M$ schemas. This $N + M$ count describes authoring effort for operations the adapters share. The compiler still instantiates the combinations an application uses. Wire limitations still apply: a BSON document has a different root contract from a JSON value, and a MessagePack extension requires a representation in the target format before it can be transcoded.

*Reader and writer contracts.*
A reader state satisfies `ReaderStateConcept` when `state.rollback(state.checkpoint())` is well formed and returns `void`. The checkpoint type is inferred. `ReaderConcept` adds the input and state types, reset and token advance, access to the input and current token, and error reporting and retrieval. `WriterConcept` asks for output and buffer types, a buffer for a `WriteRequest`, a commit of the written length, and access to errors and output. A concept check establishes well-formed operations. Each codec still has to implement the semantics of the scalars its schemas use.

TOML illustrates the freedom this leaves a reader. A dotted assignment and a later table declaration can contribute to one logical object. The TOML reader builds a structural index to reconcile them before exposing tokens. The YAML reader prepares a sequence of events. Neither strategy requires constructing a general-purpose value DOM in the shared decoder. Memory use depends on the format and the chosen storage; a collected vector also grows with the number of selected values.

== Reconstructing a diagnostic path
Successful decodes carry no stack of path segments for diagnostics. On a failure with an offset, the document API can walk the original input with a separate reader, recovering key names, object member ordinals, and array indices. The schema and its callbacks run once. Malformed input may yield only a partial path, and an offset outside the document may yield none. The original error remains available in either case.

== Specialization at the format boundary
`meta::match` uses a compile-time trie over the key spellings. Metadata depends only on the keys, so different handler types can reuse it. The trie skips runs with no branching. When only one candidate remains, a leaf verifies the full key (or the full key and terminator) before invoking its handler. Thus `user_namex` cannot select `user_name` merely by following the same branches.

`ext::EncodePipeline<W,P>` lets a writer implement the whole stored-input operation when the input view is the identity and the replacement is well formed. For a vector of integers and the standard `encode::value` pipeline, `CompactWriter` enters the array once and emits digit sequences and separators in bulk. A different encoder or custom input view can require arbitrary user work; eligibility checks retain the generic invocation path. Record-array encoding also handles the case where the destination string aliases a member of the input.

= Evaluation
== Experimental setup
The four-format and controlled pipeline measurements use revision `827de53` on an Apple M3 Max (arm64) running macOS 27.2.1. We compiled with Apple Clang 21.0.0, C++20, `-O3 -DNDEBUG`, and bundled fast_float. Google Benchmark 1.9.4 ran seven repetitions of at least 0.1 s per case. We report median CPU time. The default cases ran in randomized interleaved order; the generic writer control ran in a separate process. CPU affinity was unrestricted. The harness includes build commands, input generation, and correctness checks @harness.

== One schema, four encodings
Our first experiment decodes the same object into fresh typed storage. Its `id` is 42, its `name` is `"detector"`, and its `values` array holds signed 64-bit integers from 0 through 127. Each HOSQ writer prepares its input before timing. Each reader must reproduce every field. A timed iteration includes decoder setup, a full-document read, and destruction of the owned result. BSON spells out array indices; MessagePack can represent each small positive integer in one byte. A byte rate therefore weights these encodings differently.

#let time-bar(us) = box(width: 32mm, height: 5pt, rect(width: us / 7 * 32mm, height: 5pt, fill: accent, stroke: none))
#figure(tab(columns: (1fr, auto, auto, auto, auto), align: (left, right, right, left, right),
  table.header([*Reader*], [*Bytes*], [*µs/doc*], [*Time (0–7 µs)*], [*MiB/s*]),
  [JSON (`FastReader`)], [440], [0.669], time-bar(0.669), [627.3],
  [BSON], [1,603], [3.277], time-bar(3.277), [466.5],
  [MessagePack], [157], [1.442], time-bar(1.442), [103.8],
  [TOML], [572], [6.863], time-bar(6.863), [79.5]),
  caption: [Time to recover the same typed record (shorter bars are faster). HOSQ `827de53`, one warm input per format, 128 integers, median CPU time over seven repetitions @harness.])

MessagePack used the fewest bytes (157). JSON returned the values in the least time (0.669 µs). BSON processed more wire bytes per second than MessagePack, yet took more than twice as long per record. Each reader performs different work to initialize its state and interpret the input; the table measures those costs together.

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

== Why key order affects the decoder
An earlier experiment varied the implementation while holding the five-field projection fixed @fast-reader. The intermediate build combined integer-conversion and structural-skip changes. The third build also tried the next declared key directly against the input bytes. For the compact member `"id":`, an arm64 assembly probe showed a four-byte load and a one-byte load. A match advances to the value; a miss incurs the probe and still needs ordinary dispatch.

#figure(image("benchmarks/whitepaper-key-order.svg", width: 94%),
  caption: [Archived HOSQ ablation @fast-reader, starting at `575abf0`. Each point is median CPU µs per 2,048-record compact document, ten samples. The final probe reduced fixed-order time (299.4 to 237.9 µs) and increased shuffled-order time (371.0 to 391.6 µs). These are earlier builds, measured separately from @projection-table.])

== Controlled comparisons
*Checkpoint elision.*
To isolate the access qualifier, the first candidate always rejects; a second always accepts. Both predicates return a constant without advancing the reader. One signature nevertheless demands mutable access. An instrumented `SimpleReader` counts calls to `checkpoint` and `rollback`. The fixture contains eight array elements. A SimpleReader checkpoint copies its vector of nesting contexts. The cost of that copy depends on the reader and depth.

#figure(tab(columns: (1fr, auto, auto, auto), align: (left, right, right, right),
  table.header([*Rejecting candidate*], [*Saves*], [*Restores*], [*ns/array*]),
  [Accepts const context], [0], [0], [40.5],
  [Requires mutable context], [8], [8], [168.9]),
  caption: [This report, HOSQ `827de53` @harness. Checkpoint counts and median CPU time per eight-element array. Both variants reset and traverse the same input; only the mutable case executes the counter increments inside save and restore. The times include instrumentation.])

*Constant-key lookup.*
The lookup probe compares this matcher with a short-circuit fold over the same eight literal/handler pairs. Each batch presents eight hits and two misses in a fixed shuffled order; four registered names share `user_`. The trie took *16.0 ns* per ten lookups, and linear lookup took *14.9 ns*. For a small, repeatedly visited key set, the linear method is already competitive. This isolates lookup and handler invocation; real documents also pay for obtaining the key, decoding its value, and dealing with escaped spellings.

*Encoder replacement.*
Our third probe writes the values 0 through 2,047 into a fresh JSON string. The default specialization took *3.34 µs* per array. An empty specialization for the exact same writer and pipeline selects generic invocation and took *22.00 µs*. Both builds check their complete output against independently formatted bytes before timing. This isolates access to the replacement on one integral workload; floating-point formatting and string escaping exercise different code.

== Compilation time and binary size
The wire protocol has a compile-time counterpart: a schema of $k$ fields specializes dispatch over $k$ handlers. An early implementation defined each handler lambda inside a function specialized on the entire field tuple. Debug information for every lambda consequently repeated types for the surrounding schema. Moving construction to an entry-specific helper and indexing a stable tuple decoupled the handler's type from its neighbors.

An earlier frozen-source comparison @compile-time compiled the same translation unit on arm64 macOS with GCC 16.2.0 and C++20. With `-O0 -g`, wall time fell from *118.65 s to 38.31 s* and object size from *1,956.04 MiB to 226.06 MiB*. GCC's symbol-output phase fell from 75.40 s to 8.70 s. With `-O3` and no debug information, time changed from 54.82 s to 52.59 s and the object from 1.19 MiB to 1.20 MiB. Each cell was measured once on a shared machine. Debug emission accounts for most of the observed saving.

For a linked-size reference at revision `827de53`, we also compiled the repository’s standalone five-root workload, `bench/compile_time/decode_schema.cc`, into an arm64 Mach-O dynamic library. Apple Clang 21 took 6.67 s to compile and link it; the resulting file occupied 1,065,536 bytes. This single measurement includes the linkage and symbols of that artifact. It can be repeated from the repository root with the command below.

```sh
clang++ -std=c++20 -O3 -DNDEBUG -DHOSQ_USE_FAST_FLOAT=1 -Iinclude \
  -dynamiclib bench/compile_time/decode_schema.cc -o /tmp/libschema.dylib
```

= Related work
Glaze @glaze maps C++ members through reflection and supports explicit overrides such as `glz::meta` for wire names. reflect-cpp @reflect also exposes a reflected type model across multiple formats and supports field-level validation. Both are natural choices when an existing domain type describes the desired result. HOSQ's unit of composition is a field operation: two fields with the same C++ payload can use different matching, duplicate-handling, or borrowing rules. The cost is that an ordinary aggregate of `int` and `std::string` members needs a schema to express those rules.

Boost.Parser @boost composes parsers and synthesizes attributes from successful parses. lexy @lexy describes productions with rules and value callbacks, and gives the grammar author explicit control of branch points. HOSQ shares the idea that composition should determine both the output type and how alternatives behave. It starts composition at the structured-token boundary. A schema can decide that an array of integers is acceptable without specifying JSON brackets, MessagePack lengths, or TOML separators.

= Conclusion
#block(breakable: false)[
A field type can carry the same selection, conversion, and storage rules from one wire format to another. Encoding those rules as pipelines also exposes information for optimization. It gives the decoder two distinct pieces of information: whether a candidate can decline the current input, and whether invoking it needs mutable access to the reader. Together they explain both a measurable saving and a necessary cost. A const array predicate can decline in place; an object candidate that has crossed from key to value must recover the key position before another interpretation can proceed. Format-specific optimizations are most tractable where the same observable behavior can be checked against the generic pipeline.
]

#bibliography("whitepaper.bib", style: "ieee", title: [References])
