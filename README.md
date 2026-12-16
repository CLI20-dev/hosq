# HOSQ

HOSQ is a C++20 header-only library for decoding structured input into typed
schemas without first constructing a general-purpose DOM. Common
`hosq::types` describe integers, strings, arrays, and maps once; JSON,
MessagePack, BSON, CBOR, FlexBuffers, TOML, and YAML readers and writers
handle their wire formats.
Custom scanning, decoding, validation, and storage pipelines remain available
when an application needs more control.

Add `include` to your compiler's header search path. Each format has its own
headers under `hosq/format/<format>/`, including the CLI reader in
`hosq/format/cli/reader.hh`. The examples below use C++20.

- [Quick start](#quick-start)
- [Documentation](docs/index.html)
- [Reading and editing a DOM](docs/dom.html)
- [Design principles](docs/design-principles.md)
- [Basic schemas](#basic-schemas)
- [Common types](#common-types)
- [Decoding complete documents](#decoding-complete-documents)
- [Error locations](#error-locations)
- [Encoding with the format writers](#encoding-with-the-format-writers)
- [Other input formats](#other-input-formats)
- [Advanced: custom pipelines](#advanced-custom-pipelines)
- [Tests](#tests)
- [Benchmarks](#benchmarks)

To preview the HTML guides locally, open `docs/index.html`. For GitHub Pages,
choose **Deploy from a branch**, branch `main`, and folder `/docs`.

## Quick start

Use `hosq::types::String` for text and `hosq::Field<"name", hosq::types::String>`
for a named text field. All value types are available in `hosq::types`.
Named fields match by key regardless of input order. Every named field
is required unless it opts into missing input.

```cpp
#include <cassert>
#include <hosq/document.hh>
#include <hosq/format/json/reader.hh>

namespace t = hosq::types;

struct User {
  hosq::Field<"id", t::Uint64> id;
  hosq::Field<"name", t::String> name;
};

int main() {
  hosq::Document<User> doc;
  doc.assign(R"({"id":42,"name":"a\nb"})");
  if (auto error = hosq::parse<hosq::json::Reader<>>(doc)) return 1;
  const auto& user = *doc;
  assert(*user.id == 42);
  assert(*user.name == "a\nb");
}
```

`String` exposes decoded UTF-8 as `std::string_view` and `Array<E>` exposes
`std::span<const E::storage_type>`. Keep the [document](docs/document.md)
alive and avoid resetting or reparsing it while using these views. Move the document to transfer the result, or copy the individual values you need.
`Uint64` checks the integer category and range. It rejects
`42.0` or `"42"` as an integer. Required fields hold their decoded value directly.

### Reading fields

Use `device.config.host` for a nested object in a required or defaulted
field. If `Config` is declared `final`, use `device.config->host` instead.
Read the stored value with `*field` and its key with `hosq::key(field)`.

```cpp
assert(*user.id == 42);
assert(user.name->size() == 3);
assert(hosq::key(user.id) == "id");
```

`hosq::field<"key">(schema)` finds an entry by its constant key at compile
time. It accepts the schema aggregate (or `std::tuple`) and an Elem or Entry
that holds one, and returns the entry itself, so the stored value is
`*hosq::field<"id">(user)`. It also finds fields declared with `hosq::Optional`. A key
that is missing or appears twice is a compile-time error.

```cpp
assert(*hosq::field<"id">(user) == 42);
assert(*hosq::field<"name">(user) == "a\nb");
```

## Basic schemas

Use `hosq::Field<"key", E>` to name a value schema `E`.
An `Entry` also accepts an existing aggregate schema directly as its key or
value. For nested objects, it connects that schema to the ordinary
`scan::object | decode::to<S> | store::assign` and `encode::value` pipelines.

```cpp
#include <cassert>
#include <hosq/document.hh>
#include <hosq/format/json/reader.hh>

namespace t = hosq::types;

struct Address {
  hosq::Field<"city", t::String> city;
};
struct Profile {
  hosq::Entry<hosq::Key<"address">, Address> address;
  hosq::Field<"tags", t::Array<t::String>> tags;
  hosq::Field<"scores", t::Mapping<t::String, t::Int64>> scores;
};

int main() {
  hosq::Document<Profile> doc;
  doc.assign(R"({"address":{"city":"Kyoto"},
                   "tags":["cpp"],"scores":{"tests":3}})");
  if (auto error = hosq::parse<hosq::json::Reader<>>(doc)) return 1;
  const auto& profile = *doc;
  assert(*profile.address->city == "Kyoto");
  assert((*profile.tags)[0] == "cpp");
  const auto& scores = *profile.scores;
  assert(scores.entries().at(0).first == "tests" &&
         scores.entries().at(0).second == 3);
}
```

`*profile.address` is the stored `Address`, and `profile.address->city` reaches
its members. Existing Elem arguments retain their exact
types. An array-shaped aggregate schema uses `scan::array` instead. Accepted
schemas follow the same rules. Their fields must be Elems or
Entries. Plain C++ data structures
such as `struct { int n; }` do not acquire automatic parsing rules.

For example, `Entry<Address, t::Int64>` uses an object as its key. MessagePack
can represent such keys; JSON, BSON and TOML retain their string-key
restrictions. All traversal, validation and matching behavior comes from the
existing schema and pipeline steps. Entry adds no unknown-key, duplicate-key,
missing-field or omission policy.

To collect an array of structures, compose the traversal directly:

```cpp
using Item = hosq::Elem<
    hosq::scan::object | hosq::decode::to<User> | hosq::store::assign,
    hosq::encode::value>;
using Users = hosq::types::Array<Item>;
```

Parse into `hosq::Document<Users>`. The result exposes a
`std::span<const User>` through `doc->value()`. Keep the document alive
while using the span and any views inside its records. Each `User` retains
its schema's decoding, encoding and field policies.

## Common types

`<hosq/types.hh>` (also included by `<hosq/hosq.hh>`) provides aliases
with storage independent of the reader. In the following table, aliases
are value schemas in `t = hosq::types`. Use the same schema with
JSON, BSON, MessagePack, and TOML readers and writers; the codec determines the wire
representation and rejects values that its format cannot represent.

| Alias | Storage / meaning |
| --- | --- |
| `Int<T = std::int64_t>`, `Uint<T = std::uint64_t>` | Checked integer values; floating-point input is rejected even when integral |
| `Int8/16/32/64`, `Uint8/16/32/64` | Fixed-width signed and unsigned integers |
| `Float<T = double>`, `Float32`, `Float64` | `T` must be `float` or `double`. Range and narrowing are checked. |
| `Bool`, `Null` | `bool`, `std::nullptr_t`; strict scalar categories |
| `String` | Document-backed `std::string_view`, with escapes resolved |
| `Bytes` | Owned `BytesValue` payload and BSON binary subtype |
| `Variant<A, B, ...>` | `std::variant` of the candidate storage types, tried in declaration order |
| `Array<E>` | Document-backed `std::span<const E::storage_type>` |
| `Dom` | An independent `hosq::Dom` subtree inside a typed schema |
| `Mapping<K, V>` | `hosq::MappingValue<K::storage_type, V::storage_type>` with paired entries |
| `Instant` | `InstantValue`: Unix seconds and a nonnegative nanosecond remainder |
| `OffsetDateTime` | `OffsetDateTimeValue`: local date/time and offset in minutes |
| `LocalDateTime`, `LocalDate`, `LocalTime` | Corresponding `*Value` calendar fields, with no implicit time zone |
| `Decimal128` | `Decimal128Value`: 16 owned BSON wire bytes, without arithmetic or conversion to double |
| `ObjectId` | `ObjectIdValue`: 12 owned BSON wire bytes |
| `BsonTimestamp` | `BsonTimestampValue`: logical timestamp seconds and increment, distinct from `Instant` |
| `Extension` | `ExtensionValue`: signed MessagePack type tag and owned byte payload |

`Array<E>` has one representation. Check the span length in your schema
validation when a field requires an exact number of elements. Copying a
record copies its views. Keep the document alive for nested views too.

A document root can be a structure or an `Elem` such as `t::Array<t::Uint64>`.
The same value types work in a field, at the root, and inside a container.
Attach a key with `hosq::Field<"key", E>` from `<hosq/field.hh>` or
`<hosq/hosq.hh>`. Its default storage is `E::storage_type`.

| Field declaration | Meaning |
| --- | --- |
| `hosq::Field<"audience", t::Variant<t::Array<t::String>, t::String>>` | A named variant field |
| `hosq::Field<"ids", t::Array<t::Uint64>>` | A named array |
| `hosq::Field<"scores", t::Mapping<t::String, t::Int64>>` | A named dynamic map |
| `hosq::Optional<"nickname", t::String>` | A named field of `t::String` that may be absent on input |
| `hosq::Field<"name", t::String>` | A required string field with single-assignment storage |
| `hosq::Default<"name", t::String> name{"guest"};` | An absent key retains the supplied string |

Low-level `Elem`, `Entry`, and `Key` are available for custom pipelines.
For custom candidate selection rather than ordinary key lookup, see
[Variant candidates](#variant-candidates).

JSON constant keys and aliases use the decoded member name. For example,
`hosq::Field<"id", t::Uint64>` matches both `"id"` and `"\u0069d"` on the wire. A literal
backslash in a member name is written once in a C++ raw string, as in
`Key<R"(a\b)">` for the JSON member `"a\\b"`.

Numeric encoders pass their arithmetic storage directly to `encode::value`.

`Float` accepts floating-point wire values only, except that JSON `Float64`
(the default `Float<>`) accepts any JSON number. For example, `1` and `1.0`
both decode to binary64 `1.0`, and `-0` preserves its sign. JSON integer
fields still reject decimal and exponent spellings. The decoder interprets
floating input as binary64; conversion to a narrower type must preserve that
binary value and signed zero.
For example, `Float32` accepts `1.5` but rejects binary64 `0.1` rather than
silently rounding it. NaN payload bits are not preserved. Decimal text is
rounded to binary64 during parsing, so this is not an arbitrary precision
decimal codec.

`t::String` exposes decoded UTF-8. The reader handles
wire-specific escapes. `encode::value` escapes the stored content once for
the destination format. Copy a view to `std::string` to keep just that text.

`t::Mapping<K, V>` keeps every pair supplied by the reader in input order,
including repeated keys. Access the vector of pairs with `entries()`.

Built-in named fields use `store::once`. A second write to the same field
within an input object reports `duplicate_member`, including writes through an
alias. The decoder tracks writes in a fixed-size local bit mask. Each object
in an array has its own decoding scope.

`hosq::Field<K, E>` requires the input key. A missing required key reports
`ErrorCode::missing_required`. Construct `hosq::Default<K, E>` with an
explicit value. An absent key keeps that value, and a present key replaces it.
Both field types store and encode `E::storage_type` directly.

`hosq::Optional<K, E>` holds `std::optional<E::storage_type>`. A missing
key is allowed. The encoder skips a disengaged field and encodes a present
value using `E`, including zero, false or empty text. Test presence with
`if (record.nickname)` before accessing `record.nickname->size()`.
Use `(*record.nickname).reset()` to remove the field.

```cpp
struct Record {
  hosq::Field<"id", t::Int64> id;
  hosq::Default<"name", t::String> name{"guest"};
  hosq::Default<"count", t::Int64> count{7};
  hosq::Optional<"nickname", t::String> nickname;
};
```

All three field types accept alternate input keys through `t::alias<...>`.
Use `hosq::Entry<hosq::Key<K>, E>` to run a custom value pipeline unchanged.

With `namespace hj = hosq::json;`, `hj::Reader<>` keeps both entries of
`{"a":1,"\u0061":2}` in a `t::Mapping<t::String, t::Int64>`. To reject
repeated JSON names, use `hj::Reader<hj::ReaderOptions{.check_duplication = true}>`.
The reader compares unescaped names before any user key transformation.
If a pipeline uppercases both `"a"` and `"A"`, both resulting entries remain.
On output, the JSON writer emits each pair in order. Formats such as TOML
still reject repeated keys. A named `Field` containing a mapping keeps its
own single-write rule for the outer field.

BSON and TOML integers must fit signed 64 bits, even when the C++ storage is
`Uint64`; MessagePack and JSON support the full `Uint64` range. JSON rejects
non-finite floating-point values. BSON roots must be documents and TOML roots
must be tables; JSON/BSON/TOML object keys must be strings (BSON keys also
exclude NUL). TOML has no null or binary value, and JSON has no binary value.
`Bytes` retains BSON subtypes, including the old subtype 2 wire length;
MessagePack can represent only generic binary (subtype 0).

### Extended values and format support

Extended aliases use the owned value structs from
[`extended_value_types.hh`](include/hosq/extended_value_types.hh). Their
representation is explicit; choosing a common alias does not imply that every
wire format can express it.

| Alias | JSON | BSON | MessagePack | TOML |
| --- | --- | --- | --- | --- |
| `Instant` | Unsupported | UTC datetime (exact int64 milliseconds) | Timestamp extension (nanoseconds) | Offset date-time; encoded as UTC |
| `OffsetDateTime` | Unsupported | Unsupported | Unsupported | Native offset date-time |
| `LocalDateTime`, `LocalDate`, `LocalTime` | Unsupported | Unsupported | Unsupported | Corresponding native date/time |
| `Decimal128`, `ObjectId`, `BsonTimestamp` | Unsupported | Corresponding BSON scalar | Unsupported | Unsupported |
| `Extension` | Unsupported | Unsupported | Signed tag and opaque payload | Unsupported |

`InstantValue` stores signed Unix seconds and `nanoseconds` in `[0, 10^9)`;
for example, one nanosecond before the epoch is `{-1, 999999999}`. Writers
reject non-normalized values. BSON cannot encode sub-millisecond instants or
values outside its signed 64-bit millisecond range. MessagePack supports its
32-, 64-, and 96-bit timestamp forms and emits the smallest applicable form.

TOML local values never acquire an implicit UTC offset. An `Instant` schema
explicitly converts a TOML offset date-time with a known offset to Unix time.
This conversion rejects local date/time, unknown `-00:00` offsets, and leap
seconds instead of discarding offset metadata or normalizing a leap second.
`OffsetDateTime` preserves the offset, including unknown `-00:00`, and civil
types preserve leap-second fields. Dates use the Gregorian calendar and years
0000 through 9999. Fractional seconds must be exactly representable in
nanoseconds; nonzero sub-nanosecond digits are rejected. Encoding an `Instant`
as TOML also requires its UTC date to fit those calendar bounds.

`Decimal128` preserves its 16 bytes, including special encodings, without
numeric coercion. `BsonTimestamp` is a logical timestamp, not BSON's UTC
datetime. `Extension` retains the signed tag and payload; reserved timestamp
tag `-1` still requires a valid timestamp payload. Use `Instant` for timestamp
semantics. Unsupported combinations report an error: JSON does not invent
strings or Extended JSON objects for any of these values. Other opaque BSON
scalars can still be validated and skipped. Format-specific shorthand aliases
are deliberately deferred.

## Decoding complete documents

Prepare one input with `assign`, `read` or a supported `borrow`.
`hosq::parse<R>(doc)` consumes it and requires a complete document.
A parse error resets the result and consumes the pending input. To keep a
previous result on failure, parse into a separate document.

```cpp
hosq::Document<User> doc;
doc.assign(R"({"id":42,"name":"Ada"} true)");
auto error = hosq::parse<hosq::json::Reader<>>(doc);
assert(error.code == hosq::ErrorCode::trailing_data);
assert(!doc);
```

### UTF-8 validation

Readers check UTF-8 by default. If an upstream step already guarantees valid
UTF-8 for every text key and value, you can disable the reader's encoding
check at compile time. Use the same setting in the namespace of each format.

```cpp
namespace hc = hosq::cbor;
using Trusted = hc::Reader<hc::ReaderOptions{.check_utf8 = false}>;
using Unique = hc::Reader<hc::ParseOption().check_utf8(false).check_duplication(true)>;
```

JSON, TOML, YAML, MessagePack, CBOR, BSON and FlexBuffers all support
`.check_utf8 = false`. CLI keeps the schema first, for example
`hosq::cli::Reader<App, hosq::cli::ParseOption().check_utf8(false)>`.
The option applies to
DOM capture and built-in typed text, including `String`.
It leaves binary payloads opaque. It does not disable a pipeline's explicit
`validate::utf8`, syntax checks, escape decoding, length checks, or duplicate
key policies. Writer settings are independent. Keep validation enabled for
untrusted input. With the check disabled, malformed text can reach your
application and may be copied into output.

### Fixed-capacity Readers

JSON, MessagePack, CBOR, BSON, and FlexBuffers provide
`ZeroAllocReader<MaxDepth>`, for example `hosq::msgpack::ZeroAllocReader<16>`.
Reader frames and checkpoints stay inline, and exceeding the depth returns an
error without heap fallback. Errors retain their code, byte offset and detail,
but omit the reconstructed path. Output types and custom pipelines must
also avoid allocation if the entire decode needs to be allocation-free.

### Fixed-capacity JSON DOM

Use `StaticDom<N>` with a fixed-frame JSON reader and a writable buffer
when parsing must fit in caller-provided storage. The root, every key and
every value each occupy one node. A container counts once, plus its children.

```cpp
constexpr char json[] = R"({"name":"Ada","scores":[1,2]})";
hosq::Document<hosq::StaticDom<7>> doc;
constexpr auto size = sizeof(json) - 1;
char input[size + hosq::Document<>::padding_bytes];
std::memcpy(input, json, size);
doc.borrow(input, size);
using Reader = hosq::json::ZeroAllocReader<16>;
if (auto error = hosq::parse<Reader>(doc)) return 1;
auto name = doc.view()["name"].as<hosq::DomKind::String>();
```

The DOM stores its nodes inline and exposes a read-only `DomView`. Keep the
input at a stable address and exclusively available to the DOM. Reading an
escaped string can decode it in place. The DOM cannot be copied or moved.
The fixed path preserves repeated members and does not generate JIT code.
It reports `ErrorCode::output_too_large` when the nodes run out, without
growing the array. The reader depth and node count are independent limits.

Call `doc.reset()` to end the borrow before reusing the buffer. A new parse
discards the previous tree even if it fails. Serialization may allocate separately.

## Thread safety

HOSQ readers, writers and DOMs are **not thread-safe**. Use independent
instances, reader states and mutable buffers on each thread. If threads share
an instance, synchronize access externally, including access through a
`const` DOM, `DomView` or `DomRef`. Reading an escaped string for the first
time can modify the underlying buffer.

## Reading and editing a DOM

Use `hosq::Document<>` for a mutable, schema-free tree.

```cpp
hosq::Document<> doc;
doc.assign(R"({"name":"Alice"})");
if (auto error = hosq::parse<hosq::json::Reader<>>(doc)) return 1;
(*doc)["name"] = "Bob";
```

JSON, YAML, CBOR, MessagePack, BSON and FlexBuffers DOM readers keep repeated
members in wire order by default. Lookup returns the first match and iteration
includes every member. Equality pairs repeated keys in occurrence order.
A writer may impose its own key constraints. TOML still rejects redefinitions.

**Migration.** Replace flag expressions with a single `ReaderOptions`, a
`ParseOption()` chain, or a `WriterOptions` for output. Enable
`check_duplication` on the reader to reject repeated
decoded keys within each captured map. For example, in YAML:

```cpp
namespace y = hosq::yaml;
using StrictYaml = y::Reader<y::ReaderOptions{.check_duplication = true}>;
auto error = hosq::parse<StrictYaml>(doc);
```

CBOR, MessagePack, BSON and FlexBuffers use the same syntax in their own
namespaces. In these four formats and YAML, the option applies to DOM capture.
Typed field policies and skipped maps are unaffected. JSON also checks skipped
objects and supports combining the option with JIT settings.

```cpp
using namespace hosq::json;
constexpr auto checks = ParseOption().jit(false).check_duplication(true);
using Strict = Reader<checks.max_depth(64)>;
using Output = Writer<WriterOptions{.jit = false}>;

hosq::Document<> doc;
doc.assign(input);
auto error = hosq::parse<Strict>(doc);
```

`Strict` is the same type as
`Reader<ReaderOptions{.jit = false, .check_duplication = true, .max_depth = 64}>`.
Specify only the fields you need in declaration order, or chain setters in any order.
Each call returns a new configuration. See [Reader options](docs/reader.html).
Each format declares its own `ReaderOptions` in `reader.hh` and `WriterOptions` in `writer.hh`.

| Reader setting | Default | Effect |
| --- | --- | --- |
| `.check_utf8 = false` | Validation on | Trust the input encoding while retaining JSON syntax and escape checks. |
| `.check_duplication = true` | Off | Reject duplicate decoded keys in each object, including skipped subtrees. |
| `.jit = false` | Allowed if built and supported | Turn off native specialization for this reader. |
| `.max_depth = N` | 128 | Limit reader nesting. DOM capture also has a separate depth limit. |
| `.padding = P` | `InputPadding::none` | Declare guaranteed readable zero padding. |
| `.whitespace = M` | `WhitespaceMode::Auto` | Select a whitespace scanning strategy. |
| `.frames = S` | `hosq::FrameStorage::dynamic` | Choose reader frame storage. Duplicate checking requires dynamic storage. |

Both JSON DOM overloads, `decode::dom`, and typed decodes use the selected
reader. With checking enabled, `"a"` and `"\u0061"` conflict in the same
object. Typed field and mapping rules still apply independently.
The JSON writer accepts `jit` and `max_depth` (default 1024) independently.
Existing positional forms such as `Reader<64>` and `Writer<64>` still work.

When migrating, replace `Dom<>` and `Dom<JIT_DISABLE>` with `Dom`. Move a
JIT opt-out to both the reader and the writer to preserve the old behavior.
Replace the duplication argument on `parse` or `decode::checked_dom` with
`.check_duplication = true` on the JSON reader and use `decode::dom` for capture.

For in-situ JSON parsing, pass the entire writable span and the JSON byte count.
HOSQ clears the next 64 bytes for padding. If the span lacks room, the next
parse returns `invalid_state`. Keep the buffer alive, stable
and exclusive until `doc.reset()`, `doc->compact()` or destruction. The reader can temporarily
overwrite bytes during parsing and decodes escaped strings in place on access.

```cpp
std::string buffer = R"({"name":"Alice"})";
hosq::Document<> doc;
const auto size = buffer.size();
buffer.resize(size + hosq::Document<>::padding_bytes);
doc.borrow(buffer, size);
if (auto error = hosq::parse<hosq::json::Reader<>>(doc)) return 1;
```

The [DOM guide](docs/dom.html) covers lookup, mutation, writing to another format
and decoding a subtree into a typed schema.

## Error locations

`Error::path` is an owning `ErrorPath` (`std::vector<PathSegment>`), ordered
from the root to the failure. For decoding it locates the input byte position
in `Error::offset`. `code`, `offset`,
and `detail` retain their existing meanings. Existing positional and designated
`Error` initializers remain valid; their path defaults to empty.

Internally, decoding propagates a code-only status. Built-in Reader
states keep the original byte offset and detail without owning a path. The
public `Error` is assembled at the API boundary; its name and existing fields
are unchanged. The original custom Reader/Writer protocols remain supported.

Successful decoding does not collect paths. After a failure, a separate Reader
walks the input to locate the offset. The schema and its user pipeline are not
executed again, and the original Reader's cursor and error remain unchanged.
JSON readers replay diagnostics with a fresh reader of their own type. Diagnosis requires an independently constructible Reader/state and
an input reconstructible from the Reader's byte view. No Reader protocol
methods are added.

```cpp
hosq::Document<User> doc;
doc.assign(R"({"id":42.0,"name":"Ada"})");
const auto error = hosq::parse<hosq::json::Reader<>>(doc);
assert(error.path[0] == hosq::PathSegment::key("id"));

doc.assign(R"({"id":42.0,"name":"Ada"})");
const auto plain = hosq::parse<hosq::json::Reader<>>(
    doc, hosq::DecodeOptions{.error_path = false});
assert(plain.path.empty());
```

Pass `DecodeOptions` to `parse` to control diagnostic path collection.
The error owns its path and stays usable after the document resets.

Arrays use `PathSegment::element(index)`. Objects use `PathSegment::key(name,
ordinal)`, with the input's zero-based member ordinal. The path is identical
whether an object is decoded as an Entry schema, Mapping, or custom pipeline.
A key transformed from `"abc"` to `"ABC"` by a pipeline still appears as `"abc"`
in the diagnostic. String key escapes are decoded by the Reader's scalar
codec; names own their bytes, and punctuation is literal, not a separator.
Non-text keys, unsupported key codecs, and noncopyable Reader states use
`key_at(ordinal)` without stringifying values. Empty text keys have
`has_name == true`. `PathSegment::field` remains available for explicitly
supplied paths; the input traversal emits key and index segments.

For example, a nested error can produce `{PathSegment::key("items"),
PathSegment::element(1), PathSegment::key("a/b"), PathSegment::key("count")}`.
Returned paths survive input destruction, decoder reuse, copying, and moving.
Only key names and array/member positions are retained, never value payloads.

Paths are best effort: an unlocatable offset, a Reader reset failure, an error
at the root, or an error after the root can leave the path empty. A syntax
failure can identify only the position reached by the diagnostic Reader.
The offset is authoritative even for user-reported errors; an offset outside
the input does not acquire a schema-derived path. Directly invoking a pipeline
with a `DecodeContext` does not add a diagnostic pass. Custom Reader extensions
used during replay must support independent state; scalar codec hooks can be
called to interpret keys.

## Encoding with the format writers

The common aliases already contain encoder pipelines. Assign their stored
values, choose a writer, and call `dump<Writer>(value, output)`. This example writes
MessagePack and reads it back with the same schema:

```cpp
#include <cassert>
#include <string>
#include <hosq/hosq.hh>
#include <hosq/format/msgpack/reader.hh>
#include <hosq/format/msgpack/writer.hh>

namespace t = hosq::types;

struct User {
  hosq::Field<"id", t::Uint64> id;
  hosq::Field<"name", t::String> name;
};

int main() {
  User user;
  *user.id = 42;
  *user.name = "Ada";
  std::string output;
  if (auto error = hosq::dump<hosq::msgpack::Writer<>>(user, output)) {
    // Discard partial output on failure.
    return 1;
  }
  hosq::Document<User> decoded;
  decoded.assign(output);
  if (auto error = hosq::parse<hosq::msgpack::Reader<>>(decoded)) return 1;
  assert(*decoded->name == "Ada");
  assert(*decoded->id == 42);
}
```

Replace the writer with `bson::Writer`, `toml::Writer`, or
`json::Writer` for the same schema. The writer headers are
`hosq/format/{msgpack,bson,toml,json}/writer.hh`. Each
writer takes a `std::string&`, returns `std::string_view` from `output()`, and
implements `WriterConcept`. For BSON, MessagePack, and TOML,
`Writer<MaxDepth, MaxOutputBytes>` bounds depth and output size. Their default
depth is 64; BSON's default output limit is INT32_MAX, while MessagePack/TOML
default to the string's addressable size. Output limits include any bytes
already in the supplied string. JSON's `CompactWriter<MaxDepth>` has a default
depth of 1024 and no separate output-size template argument.
Use `json::Reader<>` and `json::Writer<>` for JSON.

Like `parse`, `dump` returns a `hosq::Error` that tests true on failure.
It constructs the writer on the supplied buffer. Start with an empty string for a standalone document.
After `hosq::parse<R>(doc)` succeeds, pass the same document to `hosq::dump<W>(doc, output)`.
Binary formats can contain embedded zeros. Use `output.data()` and `output.size()` to write all bytes.
On an encoding failure, the returned error’s `path` locates the child that failed.
Constant schema keys contribute `PathSegment::field(name)`. Tuples and ranges
contribute zero-based `element(index)` segments. A mapping value uses
`key(name, ordinal)` for an ordinary `std::string` or `std::string_view` key
written by the native value encoder. A rejected key, duplicate key, non-text
key, or custom key encoder uses `key_at(ordinal)`. Errors inside a compound
key can have further segments. Optionals and variants pass through the
location of their contained value. A root failure has an empty path.

For example, if the second string in a named array contains invalid UTF-8:

```cpp
struct Batch {
  hosq::Field<"labels", t::Array<t::String>> labels;
};
Batch batch;
*batch.labels = {"ok", std::string(1, static_cast<char>(0xff))};
std::string output;
const auto error = hosq::dump<hosq::msgpack::Writer<>>(batch, output);
assert(error);
assert(error.path == (hosq::ErrorPath{hosq::PathSegment::field("labels"),
                                     hosq::PathSegment::element(1)}));
assert(hosq::format_encode_error(error) == R"($["labels"][1]: invalid UTF-8)");
```

`format_encode_error` produces one ASCII line from the path and error code.
It prints dynamic mapping keys by ordinal, so a key containing credentials
stays private. Pass `MappingKeyDisplay::name` to include available key names
with quotes, backslashes, control bytes and non-ASCII bytes escaped.
The structured path owns its names. The formatter omits scalar values,
partial output and free-form `detail`.

Structural encoders compose with `hosq::encode_at(writer, location, operation)`.
The operation encodes one child and returns a success flag. On failure the
location callable supplies its parent segment, so a successful traversal
does not allocate a path or copy key names. A custom container step can use
the same primitive. A custom Writer can implement
`append_error_parent(PathSegment)` to collect segments from leaf to root
and return them in root-first order from `error()`. Manual writer operations
outside a located traversal report their own writer diagnostics.

Supported common values are booleans, arithmetic values, semantic UTF-8
strings, explicit `nullptr`, `BytesValue`/`BytesView`, populated `optional`,
active `variant`, ranges (arrays), `Map` with equally sized key/value ranges,
and nested schemas, subject to each format's restrictions. The extended
values follow the [format support table](#extended-values-and-format-support).
Encoding an empty optional as a value, a valueless variant, an unsupported
value, or `noop_encoder` produces an error. For a `hosq::Optional`, the encoder checks presence before writing the key.
An engaged null therefore reaches the writer: JSON, BSON, and MessagePack emit
null, and TOML reports `unsupported_type`.

MessagePack chooses the smallest integer and length/count representation;
float storage emits float32, double emits float64. Arrays/maps can be emitted
without knowing counts ahead of time: closing the container patches its header.
Map keys may be any supported value, including containers. Binary uses `bin`,
and `write_extension(int8_t, BytesView)` emits opaque extension data.
`t::Extension` owns extension payloads; `t::Instant` handles the
standard timestamp extension.

BSON requires a root document and string keys without NUL. Documents and arrays
patch their signed int32 byte lengths when closed; array indexes are generated
sequentially. Small integral storage emits int32; storage wider than 32 bits,
or unsigned values above INT32_MAX, emits int64. UINT64 values above INT64_MAX
are rejected. Floats emit IEEE binary64, with exact float32 widening. Null and
generic binary are supported. `Instant`, `ObjectId`, `BsonTimestamp`, and
`Decimal128` have native BSON codecs. Regex and code-with-scope have no
automatic C++ schema conversion or writer operation. Unsupported types are
not silently converted to strings or numbers.

TOML targets 1.0.0 and requires a root table. Each root member is one assignment,
keys are quoted and escaped, nested tables use inline tables, and arrays of
tables use arrays of inline tables. These forms preserve the same data values
as `[table]`/`[[table]]` declarations; source layout/comments are not preserved.
Floats retain a float spelling (e.g. `1.0`, `-0.0`, `inf`, `nan`); integers must
fit int64. Native calendar values and explicit `Instant` conversion follow
the format support table; null and binary are unsupported. Duplicate output
keys are errors. All three non-JSON writers reject invalid UTF-8 strings and
floating values that would lose precision when narrowed from long double to
binary64.

Writer strings are semantic characters. In particular, TOML's borrowed
`decode::string_view` remains raw: use `reader.read_string(state, std::string&)`
in a context-aware decoder step when storing values to re-encode with resolved
escapes. This keeps the existing borrowed-view API while enabling semantic
string round trips.

For manual emission, use `write_string`, `write_number`, `write_boolean`,
`write_null`, `write_binary`, plus structural `write(WriteRequest)` calls.
Low-level scalar reservations accept only semantic string bytes with context
`1`, followed by `commit(written)`; numbers use the typed methods. Output may
be partial after any error and must not be treated as a complete document.

## Other input formats

The following C++20 readers implement the same token, checkpoint, and schema
API as the JSON readers:

| Format | Reader Header / Type | Writer Header / Type | Input |
| --- | --- | --- | --- |
| MessagePack | `hosq/format/msgpack/reader.hh` (`hosq::msgpack::Reader<>`) | `hosq/format/msgpack/writer.hh` (`hosq::msgpack::Writer<>`) | `std::string_view` of binary bytes |
| BSON | `hosq/format/bson/reader.hh` (`hosq::bson::Reader<>`) | `hosq/format/bson/writer.hh` (`hosq::bson::Writer<>`) | `std::string_view` of binary bytes |
| CBOR (RFC 8949) | `hosq/format/cbor/reader.hh` (`hosq::cbor::Reader<>`) | `hosq/format/cbor/writer.hh` (`hosq::cbor::Writer<>`) | `std::string_view` of binary bytes |
| FlexBuffers | `hosq/format/flexbuffers/reader.hh` (`hosq::flexbuffers::Reader<>`) | `hosq/format/flexbuffers/writer.hh` (`hosq::flexbuffers::Writer<>`) | `std::string_view` of binary bytes |
| TOML 1.0 | `hosq/format/toml/reader.hh` (`hosq::toml::Reader<>`) | `hosq/format/toml/writer.hh` (`hosq::toml::Writer<>`) | UTF-8 `std::string_view` |
| YAML 1.2 | `hosq/format/yaml/reader.hh` (`hosq::yaml::Reader<>`) | `hosq/format/yaml/writer.hh` (`hosq::yaml::Writer<>`) | UTF-8 `std::string_view` |

For example, replace `json::Reader<>` in `parse` with
`msgpack::Reader<>` to decode a MessagePack object into the same schema.
The optional template argument limits container depth (default: 64).
`t::Bytes` holds a binary payload. `t::String` exposes decoded text tied to
the document. `decode::string_view` exposes a raw slice and can include escapes.

MessagePack supports all integer widths, IEEE floats, booleans, nil, strings,
arrays, maps (including non-string and container keys), binary payloads, and
opaque extensions. Constant object schemas require string keys and report a
mapping error for non-string keys. `decode::skip` can traverse all map key
shapes. `t::Bytes` handles binary values, `t::Extension` preserves
extension tags and payloads, and `t::Instant` handles timestamps.

BSON targets specification **1.1** and supports documents, arrays with
sequential decimal index keys, strings, int32/int64, doubles, booleans, null,
binary, and native BSON scalar types
(ObjectId, date, timestamp, decimal128, regex, code, symbol, DBPointer,
undefined, MinKey, MaxKey, code-with-scope). Document and payload lengths,
terminators, booleans, old binary lengths, and UTF-8 strings/keys are checked.
Code-with-scope additionally validates the code string, total size, and entire
scope document under the same depth limit. Common aliases decode and encode
ObjectId, UTC datetime, logical timestamp, and Decimal128. Other opaque BSON
values can be validated and skipped.

TOML targets **1.0.0**, including dotted assignments, bare/quoted/escaped keys,
all four string syntaxes, booleans, decimal/base-prefixed signed 64-bit integers,
floats (`inf`/`nan` included), nested arrays, inline tables, out-of-order table
headers, implicit parent tables, and arrays of tables. A structural index
reconciles table declarations before token traversal; it retains input spans
rather than constructing a general-purpose value DOM. Checkpoints only save
the cursor and current token. Duplicate/redefined/sealed table conflicts are
rejected according to TOML 1.0 rules.

Date/time tokens are syntactically validated (including calendar bounds).
The extended aliases decode native calendar fields or explicitly convert an
offset date-time to `Instant`; ordinary number, boolean, and string decoders
reject date/time tokens. Values can also be skipped or accessed as raw token
spans. Constant schema keys compare decoded TOML key names.
`decode::string_view` still returns borrowed raw key/value bytes, so escaped
dynamic keys, string escapes and multiline line continuations are not resolved
by that API. Multiline opening newlines and delimiters are removed from its
span. For semantic owned strings, `reader.read_string(state, output)` fills a
`std::string`, resolving escapes and multiline continuations (multiline CRLF
normalizes to LF). It also returns decoded dynamic key names and can be called
from a context-aware pipeline step returning `std::string`. Owned results
survive both the reader state and the input.

Wire syntax follows the primary specifications for
[MessagePack](https://github.com/msgpack/msgpack/blob/master/spec.md),
[BSON](https://bsonspec.org/spec.html), and
[TOML 1.0](https://toml.io/en/v1.0.0).

## Advanced: custom pipelines

Use `Elem<decoder, encoder>` to customize scanning, conversion, matching,
validation, and storage. The common aliases are compositions of these same
steps; most schemas can start with aliases and introduce custom elements only
where needed.

For a checked integer field you can specify the steps directly.

```cpp
using Count = hosq::Elem<
    hosq::scan::scalar | hosq::decode::integer<int> | hosq::store::assign,
    hosq::encode::value>;
struct Counter {
  hosq::Field<"count", Count> count;
};
hosq::Document<Counter> doc;
doc.assign(R"({"count":42})");
auto error = hosq::parse<hosq::json::Reader<>>(doc);
```


### Variant candidates

`t::Variant<A, B>` tries candidates in declaration order and stores the
first success in a `std::variant`. For objects with a discriminator such as
`"type"`, validate the expected tag in each candidate’s field pipeline.
A plain string field accepts any string.

A custom candidate can use `match::literal<V>` or `match::predicate<F>`.
Rejection lets the variant restore the reader cursor and try the next
candidate. Storage outside the candidate and effects of callbacks are not
rolled back. Ordinary fields require a non-matching pipeline. Use
`validate::match<V>` to report a validation error on those fields.

For a sequence of strings or integers, use
`t::Array<t::Variant<t::String, t::Int64>>`. Each element selects a candidate
independently. A boolean returned by `decode::custom` is data. Use
`match::predicate` for candidate selection.

`encode::value` is a terminal encoder for semantic storage values. It uses
`ext::EncodeValue<W>` and writer-specific scalar operations, while the encoder
traverses `Elem`, `Entry`, and aggregate/tuple schemas. Pass numeric
storage directly: formatting a number into a string first intentionally
encodes a string value. Existing text adapters (`encode::number`,
`encode::boolean`, `encode::string_view`) remain available. A decoder-only
custom element can use `noop_encoder`, but it must gain an encoder pipeline
before it can be encoded.

For a constant field name, the encoder uses `ext::EncodeValue<W>::key<Name>(writer)`
when the adapter provides it, otherwise it encodes the name as a string through
the same adapter. JSON's `CompactWriter` writes plain ASCII names and their
punctuation in a single append. Dynamic names still use the key element's
encoder pipeline.

A writer can specialize `ext::EncodePipeline<W, P>` for a complete stored
encoder pipeline. Its static `encode(const Storage&, W&)` receives the original
storage when the input view is the identity. Element and container-element
encoding use the same dispatch. An unsupported pipeline or storage type runs
the ordinary pipeline with its usual input snapshot.

`json::Writer` uses this hook to write standard integer, float and double
arrays in blocks. The element type selects the number formatter at compile
time. Standard vectors of flat records with constant keys and built-in scalar
fields can also be read by reference. If a record field owns the writer's
destination string, the writer takes a snapshot before emitting the array.

## Tests

With Nix, run `nix run .#build` from the repository root to build the tests and
generate `build/compile_commands.json` for clangd.
Run `nix run .#build -- --target clang-tidy` to check HOSQ headers and test
translation units with the same `.clang-tidy` configuration used by CI.

```sh
cmake -S . -B build -DCXX_HOSQ_ENABLE_TEST=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

Run `cmake --build build --target hosq_check_headers` to
compile each HOSQ header in isolation, including internal headers.

The [strict JSON corpus check](tests/json_corpus/README.md) reads pinned JSONTestSuite fixtures with the JSON Reader and DOM capture pipeline and independently parses numeric array output.

### Supported formats and external verification

External conformance corpora and cross-library interoperability checks live in
[`conformance/`](conformance/README.md) (kept separate from `tests/`) and run
together in the reproducible Nix check `nix flake check`
(`checks.format-conformance`):

| Format | External Spec Corpus | Independent Reference Interop | Latest Verified Result |
| --- | --- | --- | --- |
| **JSON** | [`nst/JSONTestSuite`](https://github.com/nst/JSONTestSuite) (`tests/json_corpus/`) | Python `json`, `yyjson` | 318 original inputs checked (95 valid, 188 invalid, 35 implementation-defined), including two duplicate-key policy cases |
| **TOML 1.0** | [`toml-lang/toml-test`](https://github.com/toml-lang/toml-test) (`ff49d10`) | Python `tomllib` | `208/208` valid accepted, `501/501` invalid rejected (`0` failures); `19` writer fixtures |
| **MessagePack** | [`kawanet/msgpack-test-suite`](https://github.com/kawanet/msgpack-test-suite) (`e04f6ed`) | Python `msgpack` (exact wire bytes + decoded values) | 233/233 upstream wire encodings matched reference values across 15 groups, plus 49 writer fixtures |
| **BSON** | [`mongodb/specifications`](https://github.com/mongodb/specifications) BSON corpus (`4597fe9`) | `PyMongo` `bson` (exact wire bytes + decoded values) | 731 canonical and 11 converted documents matched their upstream Extended JSON values, 75 decode errors rejected. HOSQ also rejects 4 noncanonical encodings the corpus permits. 180 text parse cases fall outside the BSON wire API. 20 writer fixtures |
| **CBOR (RFC 8949)** | [`cbor/test-vectors`](https://github.com/cbor/test-vectors) `appendix_a.json` (`aba89b6`) | Python `cbor2` (bidirectional) | 76 decoded values matched, including the magnitude bytes of two unwrapped bignum tags. Six unsupported encodings were rejected. 4/4 `cbor2` interop |
| **FlexBuffers** | [Google FlatBuffers Python tests](https://github.com/google/flatbuffers/blob/v25.12.19/tests/py_flexbuffers_test.py), including the golden buffer | Google `flatbuffers.flexbuffers` (bidirectional) | 60 upstream Python tests. HOSQ Reader matched 1,290 distinct wire inputs, and Google decoded HOSQ Writer output for 101 distinct JSON-compatible values. 10/10 local bidirectional cases also passed |
| **YAML 1.2** | [`yaml/yaml-test-suite`](https://github.com/yaml/yaml-test-suite) `data` (`6ad3d2c`, `402` cases) | `PyYAML` (bidirectional) | 402/402 cases pass. All 308 valid streams match upstream document boundaries and node events (284 single documents, 19 multi-document streams, 5 zero-document streams). All 256 available single JSON values match, and both reader entry points reject all 94 invalid inputs. 5/5 PyYAML interop cases pass |
| **CLI** | — | Cross-format schema parity with JSON / TOML / YAML (`tests/test_cli.cc`) | `9` unit test suites pass (long/short via `t::alias`, clusters, `--no-*`, positionals, dotted nesting, `from_argv`, `--help`) |

Use `parse<yaml::Reader<>>` for exactly one document. To read a stream, call
`reset_stream` once and advance with `next_document`. Each successful call
positions the reader before the first token of one document and starts a fresh
anchor and tag-handle scope. The input buffer must stay alive during traversal.


The YAML reader folds multiline plain and quoted scalars and supports explicit
indentation and chomping on literal and folded block scalars. In flow mappings,
a key with an omitted value decodes as null, so `{enabled}` and `{enabled:}`
give the same result.

YAML mappings accept collection keys. For example, `[a, b]: value` has one entry
whose key is the sequence `[a, b]`. Explicit keys introduced by `?` can span
multiple lines and can themselves be mappings or sequences.

YAML flow sequences support single-pair mappings. For example, `[a: b]`
decodes as `[{"a": "b"}]`, while `[a:b]` contains the string `a:b`.

The YAML reader supports anchors and aliases. For example, in
`[&defaults {port: 8080}, *defaults]` both elements decode to the same mapping
value. An alias uses the most recent preceding definition of its name.
The reader traverses the referenced value on demand. Decoding every occurrence
takes time proportional to the expanded data. Cyclic aliases return
`unsupported_feature`, and the reader's depth limit applies through aliases.

The reader resolves the YAML Core tags `!!str`, `!!null`, `!!bool`, `!!int`,
`!!float`, `!!seq`, and `!!map`, including their verbatim URI forms.
For example, `&label !!str false` and a subsequent `*label` both decode as the
string `false`. A YAML-specific pipeline can read `ctx.reader_state().tag`, a
`std::string` containing the expanded tag on scalar and collection opening
events. Untagged nodes and closing events expose an empty string.

```yaml
%TAG !u! urn:units:
---
[&d !u!meter 3, *d]
```

Both elements decode as `3` and expose the tag `urn:units:meter`. A verbatim
`!<urn:units:meter>` exposes the same name. Handles apply to one document.
The defaults expand `!meter` to `!meter` and `!!str` to `tag:yaml.org,2002:str`.
A document can redefine either handle. The reader records unknown directives
and YAML 1.x versions other than 1.2 in `ctx.reader_state().warnings` with
their byte offsets and continues under YAML 1.2 rules. Other major versions
return `unsupported_feature`.

The reader passes non-Core tags to pipelines with the original node kind in
`ctx.reader_state().token.type`. For example, `!!set {red, blue}` opens a
mapping tagged `tag:yaml.org,2002:set` whose values are null. A pipeline
can use the tag to construct a set. Likewise, `!!omap` can annotate a sequence
and `!!binary` a Base64 scalar. A pipeline that needs bytes can decode the
scalar itself.

#### Unified schema-driven round-trip & invalid matrix (`conformance/matrix/`)

The corpus checks above feed each original input to its format's reader. The matrix asks a different question. Given a value and its C++ schema, can each format carry that value through **reference encode → HOSQ read → HOSQ write → reference decode**? It also checks schema and wire errors. For example, YAML indentation is tested with the original YAML input. The same value represented as a C++ struct can also exercise JSON and BSON in the matrix.

The matrix has 276 valid cases, including 258 imported from seven pinned suites. Each [generated case](conformance/matrix/generated/) has its own C++ header and wire inputs. Each column counts cases that its format and reference codec can represent. CI compiles the checked-in headers and tests the stored inputs. After changing a [source case](conformance/matrix/cases/) or a pinned corpus, regenerate the fixtures with `nix run .#generate-cases` and commit them.

| Suite | json | toml | msgpack | bson | cbor | flexbuffers | yaml |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `core` | 6/6 | 6/6 | 6/6 | 6/6 | 6/6 | 6/6 | 6/6 |
| `json-suite` | 23/23 | 8/8 (15 skip) | 23/23 | 9/9 (14 skip) | 23/23 | 22/22 (1 skip) | 23/23 |
| `toml-suite` | 110/110 | 110/110 | 110/110 | 110/110 | 110/110 | 102/102 (8 skip) | 110/110 |
| `cbor-suite` | 8/8 (4 skip) | 4/4 (8 skip) | 12/12 | 5/5 (7 skip) | 12/12 | 9/9 (3 skip) | 10/10 (2 skip) |
| `msgpack-suite` | 10/10 (1 skip) | 6/6 (5 skip) | 11/11 | 6/6 (5 skip) | 11/11 | 11/11 | 10/10 (1 skip) |
| `bson-suite` | 9/9 (2 skip) | 8/8 (3 skip) | 11/11 | 11/11 | 11/11 | 11/11 | 9/9 (2 skip) |
| `yaml-suite` | 76/76 (1 skip) | 39/39 (38 skip) | 77/77 | 46/46 (31 skip) | 77/77 | 77/77 | 77/77 |
| `flexbuffers-suite` | 23/23 (3 skip) | 5/5 (21 skip) | 26/26 | 10/10 (16 skip) | 26/26 | 24/24 (2 skip) | 23/23 (3 skip) |
| **Valid Total** | **265/265** (11 skip) | **186/186** (90 skip) | **276/276** | **203/203** (73 skip) | **276/276** | **262/262** (14 skip) | **268/268** (8 skip) |
| **Schema Invalid** | 6/6 | 6/6 | 6/6 | 6/6 | 6/6 | 6/6 | 6/6 |
| **Wire Invalid** | 8/8 | 8/8 | 3/3 | 8/8 | 3/3 | 2/2 | 2/2 |

To run all external conformance and interoperability checks via Nix:

```sh
nix flake check
```

### TOML corpus verification

The reproducible checker in [`tests/support`](tests/support) uses
[`toml-lang/toml-test`](https://github.com/toml-lang/toml-test), pinned for this
validation to `ff49d109861c1ad25af53f687f2aef19ab650600`.
It checks the TOML 1.0 list: invalid rejection, valid acceptance, decoded key
and container/type structure, and scalar values against golden JSON. The checker
reads 47 calendar values in 19 upstream fixtures through the typed temporal API and compares local dates,
times, fractional seconds and UTC offsets. Strings use the owned `read_string` API.

With that corpus checked out in `/tmp/hosq-toml-test`:

```sh
nix develop --command clang++ -std=c++20 -O1 -Iinclude \
  tests/support/toml_conformance.cpp -o build/toml_conformance
python3 tests/support/check_toml_conformance.py \
  build/toml_conformance /tmp/hosq-toml-test
```

### Independent writer checks

[`tests/support/writer_interop.cpp`](tests/support/writer_interop.cpp)
generates synthetic fixtures. The companion
[`check_writer_interop.py`](tests/support/check_writer_interop.py) compares exact MessagePack/BSON bytes and decoded
values with Python `msgpack` and PyMongo, and checks TOML/JSON values with
`tomllib`/`json`, including keys, Unicode/control escapes, nested tables/table
arrays, numeric boundaries, float types and negative zero. It is separate from
reader/writer round-trip unit tests.

```sh
nix develop --command clang++ -std=c++20 -O1 -Iinclude \
  tests/support/writer_interop.cpp -o build/writer_interop
nix shell --impure --expr '
  let f = builtins.getFlake (toString ./.);
      pkgs = import f.inputs.nixpkgs { system = builtins.currentSystem; };
  in pkgs.python3.withPackages (ps: [ ps.msgpack ps.pymongo ])
' --command python3 tests/support/check_writer_interop.py build/writer_interop
```

This uses a temporary environment from the existing flake's Nixpkgs and does
not install anything into a global profile.

## File smoke tests and fetched conformance corpus

The normal CTest suite includes small fixed JSON, BSON, MessagePack and TOML
files in [`tests/fixtures`](tests/fixtures/README.md), including malformed inputs. Each valid file is decoded
into the same schema, checked against known values, encoded and decoded again.
These complement the existing typed-value encode/decode tests and wire-specific
boundary tests. Semantic equality is checked rather than requiring the same
formatting or integer-width choices on re-encoding. The fixtures are hand-authored
or constructed directly from the wire specifications, not generated by HOSQ.

To run the CMake tests in the conformance shell and the external suites, use:

```sh
nix develop path:.#conformance --command cmake -S . -B build-conformance -DCXX_HOSQ_ENABLE_TEST=ON
nix develop path:.#conformance --command cmake --build build-conformance -j4
nix develop path:.#conformance --command ctest --test-dir build-conformance --output-on-failure
nix build path:.#checks.aarch64-darwin.format-conformance
```

Replace `aarch64-darwin` with the current Nix system on other hosts. The last
command runs the external checks listed above. It is also available through
`nix flake check path:.`. The `path:.` form includes local untracked files.

Nix fetches the six suites at the revisions in
[`conformance/sources.json`](conformance/sources.json) with the content hashes
in [`flake.nix`](flake.nix). The FlexBuffers tests and golden buffer come from the
FlatBuffers source in the locked nixpkgs. Tests read these inputs from the Nix
store and can run offline once the inputs are present. Plain CMake adds the TOML
corpus test only when `HOSQ_TOML_CORPUS` is supplied as an environment
variable or CMake cache path. The conformance shell sets it automatically.

## Benchmarks

The [benchmark overview](docs/benchmarks/index.html) compares read and write
times across seven formats. Switch between typed records and DOMs, or view
the [summary table](docs/benchmarks/index.html#summary). Five schemas and seven
controlled profiles run on every format. JSON adds GeoNames and Natural Earth.
The [median times](docs/benchmarks/data/summary.csv) are in µs per document.
For JSON DOM reads, compare [original and shuffled keys](docs/benchmarks/index.html#json-inputs)
or [fresh, reused and prepared documents](docs/benchmarks/index.html#lifecycle).
The [suite guide](bench/README.md) describes the input fixtures, model types, validation and commands.
See [correctness and representation trade-offs](docs/benchmarks/index.html#tradeoffs) and the
[ARM64 / x86_64 optimization analysis](docs/benchmarks/optimization-analysis-2026-12-09.md) for a
breakdown of where HOSQ leads and where remaining gaps come from semantic guarantees (such as
the duplicate-key rejection enabled in that run) or C++ container allocation costs.

### Scalar codec boundary

Common typed decoders request semantic values through
`hosq::ext::DecodeSemanticScalar<R>`. A reader may implement
`read_semantic(state, output)` or specialize the adapter without exposing its
state layout. Numeric codecs produce `SemanticNumber` (signed/unsigned 64-bit
integer or binary64); common pipelines then enforce the requested category,
range and precision. Bool, null and bytes use the same boundary. String source
extraction uses `ext::DecodeStringSource<R>` (or the Reader hook
`read_string_source(state, std::string_view&)`); explicit string conversions use
format-owned adapters independently of scalar interpretation.
A codec conversion failure must record a Reader error. Existing dedicated
string/binary hooks remain supported.

JSON and TOML own their string-literal parsing helpers. Decoding does not
extend borrowed input life.
