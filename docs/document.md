# Reading into a Document

Choose the result type when you create the document. Choose the wire format
when you parse. Keep the document alive while using its views.

| You need | Document | Input |
| --- | --- | --- |
| Known fields | `hosq::Document<User>` | `read` or `assign` |
| A mutable tree | `hosq::Document<>` | `read` or `assign` |
| In-place JSON | `hosq::Document<>` | `borrow` a writable buffer |
| Fixed JSON storage | `hosq::Document<hosq::StaticDom<N>>` | `borrow` with `json::ZeroAllocReader<Depth>` |

## Read a typed document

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

## Read a DOM

`hosq::Document<>` is shorthand for `hosq::Document<hosq::Dom>`. The reader
stays the same when you switch from a schema to a tree.

```cpp
hosq::Document<> tree;
tree.assign(std::string_view{R"({"user":{"name":"Ada"}})"});
if (auto error = hosq::parse<hosq::json::Reader<>>(tree)) return 1;
auto root = tree.view();
```

Use `hosq::Document<> doc(128);` to reserve space for 128 nodes, counting object
keys and containers. The reservation can grow. `doc.view()` returns an empty
view before parsing or after reset. Views of a published DOM stay valid when
ownership moves to another document. Typed text and array fields expose views into document storage.

## Field storage and lifetime

| Schema | Field storage | Lifetime |
| --- | --- | --- |
| `types::String` | `std::string_view` | Decoded UTF-8 in the document |
| `types::Array<E>` | `std::span<const E::storage_type>` | Contiguous elements in the document |
| `types::Dom` | Mutable DOM field | Independent subtree |

Move the document to transfer its views and backing storage together.
Copying a view leaves its lifetime unchanged. Copy the text or elements you
need before resetting the document. A shallow copy of an array of records
can still contain views into the original document.

The document stores the input once. Plain text can refer directly to those
bytes. Decoded text and array elements can use the document arena. Some
readers retain a temporary allocation when the final size becomes known
only after decoding. A view does not guarantee zero heap allocation.

A copied `hosq::Dom` is independent. Moving out a DOM
can preserve references to the wire. Compact the DOM before moving it out
if its backing bytes will disappear.

## Ownership and reuse

| After this operation | Pending input | Previous result and views |
| --- | --- | --- |
| `assign` or successful `read` | Ready | Still valid |
| Failed file or stream read | None | Still valid |
| Successful `parse` | Consumed | Replaced by the new result |
| Failed `parse` or `reset` | None | Discarded |

An ordinary document has a single owner. Moving the document transfers its
state without relocating decoded views. If multiple owners are needed, use
`std::shared_ptr<hosq::Document<T>>` and synchronize access, including lazy
string reads. The result is mutable. A manually assigned string view or span
still depends on its own backing storage.

* `assign(std::string_view)` copies bytes. Passing an rvalue string permits
  storage transfer. `read(path)` and `read(stream)` prepare bytes with the same
  64-byte zero padding, excluded from the logical input length.
* `if (doc)` tests for a result. Parsing without new input returns `invalid_state`.
* Call `reset()` to release a borrow and reuse input capacity and dynamic
  DOM nodes. Typed fields may allocate again.

## Borrow a JSON buffer

For in-situ JSON use `Document<>` and `doc.borrow(buffer, size)`.
Keep the exact writable range stable and exclusive through the last use or
reset. Pass the full writable span with at least 64 bytes after the JSON byte count. HOSQ clears those bytes. In-place string decoding can change bytes.
For fixed storage use `Document<StaticDom<N>>` with `json::ZeroAllocReader<Depth>`.
It supports both `assign` and `borrow` and holds the nodes inline. It cannot be moved.

## Project a subtree

Project a DOM into a schema by snapshotting a subtree. The original document
may be destroyed after `assign`.

```cpp
hosq::Document<User> user;
user.assign(root["user"]);
tree.reset();
auto error = hosq::parse<hosq::DomReader>(user);
```

## Command-line and binary input

For command-line input, prepare bytes with `doc.assign(hosq::cli::from_argv(argc, argv))`
and use `hosq::parse<hosq::cli::Reader>(doc)`. The reader infers the schema from
the document. Binary formats can use the same string input with explicit byte
lengths, including embedded zeroes.

## Compare costs

The [format benchmarks](https://gen740.github.io/hosq-bench/#summary) time a fresh document,
including input copy, padding, parsing and destruction. HOSQ typed benchmarks
use document-backed strings and spans.

For [JSON DOM reads](https://gen740.github.io/hosq-bench/#lifecycle), choose the measurement
that matches where your bytes come from.

| Use case | Timed operations |
| --- | --- |
| One document | Construct, `assign`, `parse`, destroy |
| A loop receiving new bytes | `reset`, `assign`, `parse` on the same document |
| Bytes already prepared by the caller | `parse` on an assigned document |

The last measurement still uses an owned, padded buffer. A borrowed writable
buffer has a different lifetime contract. None of these measurements includes
walking the tree or decoding deferred values on access.

The [reuse benchmarks](https://github.com/gen740/hosq-bench/tree/main/studies/document) cover all seven formats.
