# Reading into a document

Include `<hosq/document.hh>` and the reader for the format. Prepare bytes first,
then select the reader. The same API accepts a typed field schema or the DOM.

```cpp
#include <hosq/document.hh>
#include <hosq/format/json/reader.hh>

struct User {
  hosq::Field<"name", hosq::types::String> name;
};

int main() {
  hosq::Document<User> doc;
  if (auto io = doc.read("user.json")) return 1;
  if (auto error = hosq::parse<hosq::json::Reader<>>(doc)) return 2;
  return doc->name->empty() ? 3 : 0;
}
```

Use `hosq::Document<>` for `hosq::Document<hosq::Dom>`. After parsing,
`doc->view()` gives access to the DOM. Existing field types retain their
conversion rules. The default string and dynamic array now expose views.

## Migrating typed schemas

| Schema | Field storage | Lifetime |
| --- | --- | --- |
| `types::String` | `std::string_view` | Decoded UTF-8 in the document |
| `types::Array<E>` | `std::span<const E::storage_type>` | Contiguous elements in the document |
| `types::OwnedString` | `std::string` | Independent |
| `types::Vector<E>` | `std::vector<E::storage_type>` | Owns the sequence |

Keep a copy of `doc` or `auto user = doc.share()` when retaining a result.
A subsequent successful parse replaces the published value. Copying a view or
a struct containing one does not pin the old result. A default value or a
manually assigned view still requires its own backing storage.

Use the owning types recursively with standalone `parse<R>(value, input)`,
DOM subtree conversion and CLI decoding. Decoding a view without document
storage reports `invalid_state`. Existing integer extents, `reserve<N>` and
`inline_capacity<N>` keep their explicit array storage policies.

JSON can reference plain text directly. Escapes are resolved before the
view is published. Reader scratch and decoded text are retained or copied
when required. Numeric arrays require typed storage. The JSON reader can
place short sequences in a document arena and retain a growable buffer
for longer sequences. This API does not promise zero allocations.

## Input and lifetime

- `doc.read(path)` reads a regular file in binary mode. `doc.read(stream)` reads
  from the current position to EOF. Both return a `std::error_code`.
- `doc.assign(view)` copies bytes. `doc.assign(std::move(text))` transfers a
  `std::string`. If its capacity is insufficient, appending the padding can
  relocate the input. Do not retain pointers into the transferred string.
- Each successful preparation supplies 64 zero bytes outside the logical
  input. JSON can read the padded tail directly. Embedded zeros are input,
  so trailing garbage and truncated values still fail.
- `doc.prepared()` indicates pending input. Parsing consumes it once. A failed
  read clears pending input. A failed read or parse preserves the last
  successful result. Check the error before using the result.
- `bool(doc)` indicates a published result. Only then use `*doc` or `doc->`.
  Copying a document shares its published state and copies pending bytes.
  Moving transfers both. `doc.share()` returns a `std::shared_ptr<const T>`
  that keeps the value and its backing bytes alive across later parses.
  A view or a copy of a struct containing views cannot do this on its own.
- A shared JSON DOM can decode escapes on first access, including through a
  const view. Do not access the same state concurrently. The document and
  parser may allocate memory for the published state and DOM nodes.

## JSON DOM scanning

On little-endian ARM64 with C++23 string overwrite support, the default JSON
reader can index quotes, escapes and control bytes while checking UTF-8.
For prepared input it reuses a stack bitmap covering 8 KiB at a time. Small
inputs and inputs above the full-index budget use other string scanners.
The ordinary copying DOM overload can still build its bitmap during the copy.

The raw mutable-buffer DOM overload still accepts unpadded memory and retains
its bounded parser. Use that overload when the caller manages the lifetime
and cannot transfer ownership.
