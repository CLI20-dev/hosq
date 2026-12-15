# Reflection for typed documents

Design proposal for review. The examples below describe a proposed API.
The C++20 API remains available. The first implementation targets GCC 16
with libstdc++, `-std=c++26 -freflection` and an explicit
`#include <hosq/reflection.hh>`. Reflection is a schema source shared by
readers and writers. It does not add a new document or parser type.

## The overview example with reflection

Compare this proposed `example.cc` with the [C++20 example](index.html#pattern-keys).
Both use the same `snapshot.json`, print `tokyo/edge-01/eth1 down` and write
the entire snapshot to `snapshot.msgpack`. The input uses a hyphen in the site identifier.

```json
{
  "site-id": "tokyo",
  "devices": [
    {
      "host": "edge-01",
      "eth0": {"up": true, "mbps": 1000},
      "eth1": {"up": false, "mbps": 0}
    },
    {
      "host": "edge-02",
      "eth3": {"up": true, "mbps": 100}
    }
  ]
}
```

```cpp
#include <cstdint>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <hosq/reflection.hh>
#include <hosq/format/json/reader.hh>
#include <hosq/format/msgpack/writer.hh>
#include <rexc/static.hh>

namespace a = hosq::attr;

struct Port {
  bool up;
  std::uint64_t mbps;
};

struct Device {
  std::string_view host;

  [[=a::keys<rexc::regex<"eth[0-9]+">>]]
  std::span<const std::pair<std::string_view, Port>> ports;
};

struct Snapshot {
  [[=a::key<"site-id">]]
  std::string_view site_id;

  std::span<const Device> devices;
};

int main() {
  hosq::Document<Snapshot> doc;
  if (doc.read("snapshot.json")) return 1;
  if (hosq::parse<hosq::json::Reader<>>(doc)) return 1;

  for (const auto& device : doc->devices) {
    for (const auto& [name, port] : device.ports) {
      if (!port.up)
        std::cout << doc->site_id << '/' << device.host
                  << '/' << name << " down\n";
    }
  }

  std::string bytes;
  if (hosq::dump<hosq::msgpack::Writer<>>(*doc, bytes))
    return 2;

  std::ofstream out("snapshot.msgpack", std::ios::binary);
  out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  out.close();
  return out ? 0 : 3;
}
```

`a::key<"site-id">` maps the C++ member `site_id` to the literal key
`site-id` for both input and output. The hyphen is part of the key.
`a::keys` collects each matching port name and its decoded `Port` value.
The key `eth1` stays beside `host` when written. A reflected member is a
normal C++ value. Explicit HOSQ fields retain their existing accessors.

## Add a rule only where the schema differs

If the application calls the member `name` and requires 1 to 253 bytes, change just the declaration below and use `device.name`
in the loop. This version rejects empty and overlong names.

```cpp
namespace v = hosq::validate;

struct Device {
  [[=a::key<"host">, =a::read(v::size_range<1, 253>)]]
  std::string_view name;

  [[=a::keys<rexc::regex<"eth[0-9]+">>]]
  std::span<const std::pair<std::string_view, Port>> ports;
};
```

The comma separates independent annotations. Use `|` inside a pipeline
when order matters. Keep short operations inline and give longer chains a
domain name. The key and pipeline can also occupy separate lines.

## Derivation rules

| Member declaration | Derived behavior |
| --- | --- |
| `bool`, signed or unsigned integer, `float`, `double` | Use the corresponding typed scalar with the same storage type and range checks. |
| `std::string_view` | Use the decoded text and lifetime of `t::String`. |
| Public aggregate `T` | Derive the member schema recursively. |
| `std::span<const T>` | Use an array of recursively decoded elements in document storage. |
| `std::optional<T>` | Missing leaves the field disengaged on a fresh object. Omit it on write. Explicit null follows the inner codec. |
| `hosq::Field`, `Default`, `Optional` | Use the existing declaration verbatim, including its key and policy. |
| `[[=a::mapping]] std::span<const std::pair<K,V>>` | Read one nested object under the member name. Keep the pairs in reader order. |
| `[[=a::keys<Matcher>]] std::span<const std::pair<std::string_view,V>>` | Collect matching siblings. Emit their keys at this member's position. |

A bare span always denotes an array. An unannotated pair element needs a
supported pair codec or a diagnostic. Never infer a map solely from a pair.
The annotated pair spans need a document-backed collector. Existing
`MappingValue` remains unchanged. A span must never point into a temporary
mapping. Keep pair storage alive through document moves and destroy any
nontrivial elements on reset. Read-only spans do not permit editing keys.

## Put the pipeline on the member

Use standard C++26 annotations with constant expressions. Use a single
annotation per direction and the existing `|` operator for order. A compiler
must diagnose an unknown HOSQ directive. Ignore unrelated annotations.

```cpp
struct MilliToSeconds {
  constexpr double operator()(double ms) const { return ms / 1000.0; }
};
struct SecondsToMilli {
  constexpr double operator()(double s) const { return s * 1000.0; }
};

struct Timings {
  [[=a::key<"latency_ms">]]
  [[=a::read(v::min<0> | hosq::step<MilliToSeconds>)]]
  [[=a::write(hosq::step<SecondsToMilli>)]]
  double seconds;
};
```

Read `{"latency_ms":250}` as `seconds == 0.25`. Writing the same value
produces 250 milliseconds. The conversion uses floating-point arithmetic.
The read validator does not run on write. Existing reader validators report
through the reader context, so using one as a writer step must be diagnosed.

| Annotation | Composition |
| --- | --- |
| none | Derive the wire key from the C++ identifier and the codec from the type. |
| `a::read(p)` | Inferred value decoder → p → field storage policy. |
| `a::write(q)` | Stored value → q → inferred encoder. |
| `a::codec<E>` | Use the complete existing Elem E in both directions under normal field policy. |
| `a::key<"wire">`, `t::alias<"old">` | Override the output name or add literal input spellings. |
| `a::use_default` | Keep the member initializer if absent and emit the value on write. |

The simple hooks operate on the whole decoded member payload before optional
wrapping and after unwrapping on write. They do not walk individual elements.
If a wire type differs from the stored type, select a complete codec.

```cpp
using BoundedPort = hosq::Elem<
    hosq::scan::scalar | hosq::decode::unsigned_integer<std::uint16_t> |
    v::min<1u> | hosq::store::assign,
    hosq::encode::value>;

struct Endpoint {
  [[=a::codec<BoundedPort>]]
  std::uint16_t port;

  [[=a::use_default]]
  bool tls = true;
};
```

Keep custom effects and error order. Do not infer a reverse transformation.
Reject duplicate direction annotations, a full codec combined with a hook,
storage steps inside hooks, matching terminals, and storage type mismatches.
Check write compatibility for the selected writer. A missing value bypasses
read hooks. Omitted output bypasses write hooks. An initializer alone never
makes a required member optional.

## Keys and errors

- Literal names and aliases take precedence across the object. Reject
  collisions between declared spellings at compile time.
- On a literal miss, try matchers in declaration order. Collect each member
  once. A required group needs at least one match. An optional group can be
  absent. Preserve duplicates when the reader accepts them. Enforce the
  selected reader's duplicate and UTF-8 policies.
- A single dynamic key needs its own stored name for output. Use the existing
  `hosq::Field<Matcher, E>` for that case. Do not discard the name on a
  plain scalar member.
- Keep the input key and array index in reader errors. Preserve existing
  writer diagnostics, including the index of each emitted pair.
- Reject conflicting key policies, annotations on explicit fields, and
  unsupported member types. Start with public, non-static, named, writable
  data members of default-constructible aggregates without bases. Reject
  unions, bit-fields, references, raw pointers and recursive schemas in v1.
  Do not silently drop private or otherwise unsupported state.

## Implementation order and acceptance

1. Probe native GCC 16 and libstdc++ with `<meta>`, `^^`, member queries,
   `annotations_of` and splicing. Check the feature macros and the actual
   operations. Keep reflection syntax outside C++20 headers. Include the
   opt-in header consistently across translation units using the same schema.
2. Build compile-time member descriptors with names, codec, presence policy
   and direct access to the actual member. Reuse existing literal dispatch,
   typed pipelines and error handling. Do not reinterpret a raw aggregate
   as a tuple of Field objects. Keep existing fast paths only where their
   assumptions hold.
3. Compare plain members, nested arrays, aliases, defaults, custom hooks and
   full codecs against handwritten schemas. Test missing, duplicate, invalid,
   escaped and shuffled keys. Count callback invocations on success and error.
4. Add document-backed pair spans, then sibling collection. Test zero, one
   and many matches, moves, resets, failed parses, destruction and output
   order. Verify every supported format against the explicit schema.
5. Keep C++20 tests on GCC and Clang. Add GCC 16 reflection tests for valid
   and ill-formed declarations, sanitizer runs and a comparison with explicit
   fields for compile time, allocations and throughput.

## Key lookup

In C++20, `hosq::key(field)` reads a literal name or the key captured by
a pattern. A reflected member such as `snapshot.site_id` is an ordinary
`std::string_view`. Its value alone cannot identify the declaration.
The proposed `hosq::key<&Snapshot::site_id>()` uses member metadata to
return the annotated wire name `"site-id"`, falling back to the member
identifier when no name is specified. For a collection of matched siblings,
read the actual keys from the pairs. There is no single output name.

## References

- [GCC C++26 support](https://gcc.gnu.org/projects/cxx-status.html#cxx26)
- [P2996R13 reflection](https://wg21.link/p2996r13)
- [P3394R4 annotations](https://wg21.link/p3394r4)
- [HOSQ design principles](design-principles.md)
