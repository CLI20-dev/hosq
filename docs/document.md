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

Use `hosq::Document<>` for `hosq::Document<hosq::Dom>`. Use
`hosq::Document<> doc(128);` to reserve space for 128 nodes, counting object
keys and containers. The reservation can grow. `doc.view()` returns an empty
view before parsing or after reset. Views of a published DOM stay valid when
ownership moves to another document. Existing field types retain their
conversion rules. The default string and dynamic array now expose views.

## Migrating typed schemas

| Schema | Field storage | Lifetime |
| --- | --- | --- |
| `types::String` | `std::string_view` | Decoded UTF-8 in the document |
| `types::Array<E>` | `std::span<const E::storage_type>` | Contiguous elements in the document |
| `types::OwnedString` | `std::string` | Independent |
| `types::Vector<E>` | `std::vector<E::storage_type>` | Owns the sequence |
| `types::Array<E, N>` | `std::array<E::storage_type, N>` | Exactly N elements |
| `types::Vector<E, types::reserve<N>>` | Vector with an initial reservation | Owns the sequence |
| `types::Vector<E, types::inline_capacity<N>>` | Small vector | Owns the sequence |
| `types::Dom` | Mutable DOM field | Independent subtree |

A vector owns its elements. Those elements may still contain views. To take
a whole value out of the document use owning fields throughout, or explicitly
copy the data you need. A copied `hosq::Dom` is independent. Moving out a DOM
can preserve references to the wire. Compact the DOM before moving it out
if its backing bytes will disappear.

## Ownership and reuse

An ordinary document has a single owner. Moving the document transfers its
state without relocating decoded views. If multiple owners are needed, use
`std::shared_ptr<hosq::Document<T>>` and synchronize access, including lazy
string reads. The result is mutable. A manually assigned string view or span
still depends on its own backing storage.

* `assign(std::string_view)` copies bytes. Passing an rvalue string permits
  storage transfer. `read(path)` and `read(stream)` prepare bytes with the same
  64-byte zero padding, excluded from the logical input length.
* `prepared()` reports pending input. Preparing another input or failing
  to read a file leaves the published result intact. An I/O error cancels
  the pending input.
* `parse<R>(doc)` consumes one prepared input. It discards the previous result
  and invalidates its views even on failure. On error the document is empty.
  `if (doc)` tests for a result. Dereference only after success.
* `reset()` drops the input, result and any borrow. It allows reuse of input
  capacity and dynamic DOM nodes. Typed fields may allocate again.

## Other inputs

For in-situ JSON use `Document<>` and `doc.borrow(buffer.data(), buffer.size())`.
Keep the exact writable range stable and exclusive through the last use or
reset. Caller padding is unnecessary. In-place string decoding can change bytes.
For fixed storage use `Document<StaticDom<N>>` with `json::ZeroAllocReader<Depth>`.
It accepts only borrowed input and holds the nodes inline. It cannot be moved.

Project a DOM into a schema by snapshotting a subtree. The original document
may be destroyed after `assign`.

```cpp
hosq::Document<User> user;
user.assign(tree->view()["user"]);
auto error = hosq::parse<hosq::DomReader>(user);
```

For command-line input, prepare bytes with `doc.assign(hosq::cli::from_argv(argc, argv))`
and use `hosq::parse<hosq::cli::Reader>(doc)`. The reader infers the schema from
the document. Binary formats can use the same string input with explicit byte
lengths, including embedded zeroes.
