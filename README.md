# HOSQ

HOSQ is a header-only C++20 library for reading and writing **JSON, TOML, YAML, MessagePack, CBOR, BSON and FlexBuffers**.

Decode directly into a **C++ struct** when you know the schema. Use a **mutable DOM** to inspect and edit documents with unknown fields. Both use the same `parse` and `dump` functions. You can read one format and write another.

[Documentation on GitHub Pages](https://gen740.github.io/hosq/) · [Getting started](https://gen740.github.io/hosq/getting-started.html) · [Type mapping](https://gen740.github.io/hosq/type-mapping.html) · [Benchmarks](https://gen740.github.io/hosq-bench/)

## Read JSON into a struct

Read a JSON configuration into a `Server` and write it as MessagePack. Fields match by key in any order.
Both fields are required, and `Uint16` checks that the port is an integer between 0 and 65535.

```cpp
#include <string>

#include <hosq/document.hh>
#include <hosq/format/json/reader.hh>
#include <hosq/format/msgpack/writer.hh>

namespace t = hosq::types;

struct Server {
  hosq::Field<"host", t::String> host;
  hosq::Field<"port", t::Uint16> port;
};

int main() {
  hosq::Document<Server> doc;
  doc.assign(R"({"host":"localhost","port":8080})");
  if (hosq::parse<hosq::json::Reader<>>(doc)) return 1;

  std::string bytes;
  if (hosq::dump<hosq::msgpack::Writer<>>(doc, bytes)) return 1;
}
```

`*doc->host` is a `std::string_view` into storage managed by the document.
Copy the text if you need it after resetting, reparsing or destroying the document.

## Edit a DOM

Read the same JSON into `hosq::Document<>` without declaring a struct. Change the port and keep the other fields intact.

```cpp
#include <iostream>
#include <string>

#include <hosq/document.hh>
#include <hosq/format/json/reader.hh>
#include <hosq/format/json/writer.hh>

int main() {
  hosq::Document<> doc;
  doc.assign(R"({"host":"localhost","port":8080})");
  if (hosq::parse<hosq::json::Reader<>>(doc)) return 1;

  (*doc)["port"] = 9000;

  std::string output;
  if (hosq::dump<hosq::json::Writer<>>(doc, output)) return 1;
  std::cout << output << '\n';
}
```

```json
{"host":"localhost","port":9000}
```

You can also mix the two approaches. Declare a field as `hosq::Field<"payload", t::Dom>` to keep that subtree open to inspection while checking the rest of the schema.

## Build

Add this repository’s `include/` directory to your compiler’s search path.
To run either example from the repository root, save it as `example.cc` and run the following commands.

```sh
c++ -std=c++20 -Iinclude example.cc -o example
./example
```

For CMake projects with HOSQ checked out under `vendor/hosq`, link the header-only target.

```cmake
add_subdirectory(vendor/hosq)
target_link_libraries(my_app PRIVATE hosq::hosq)
```

## Guides

| Task | Guide |
| --- | --- |
| Choose field types, defaults and optional values | [C++ API](https://gen740.github.io/hosq/api.html) |
| Look up keys, edit values and decode a subtree into a struct | [DOM guide](https://gen740.github.io/hosq/dom.html) |
| Read files, borrow buffers and reuse storage | [Document lifetime](https://gen740.github.io/hosq/document.html) |
| Configure UTF-8 and duplicate key checks | [Reader options](https://gen740.github.io/hosq/reader.html) |
| Parse JSON with fixed storage | [Zero allocation](https://gen740.github.io/hosq/zero-allocation.html) |
| Customize decoding, validation and encoding | [Pipelines](https://gen740.github.io/hosq/pipelines.html) |

Formats differ in the values they can represent. Check the [type mapping table](https://gen740.github.io/hosq/type-mapping.html) before converting data. For example, a TOML local date has no direct JSON representation.

## Development

- [C++ reference and examples](docs/reference.md) · [Design principles](docs/design-principles.md)
- [Tests](tests/) · [Conformance and interoperability](conformance/README.md)
- [Run the benchmarks](https://github.com/gen740/hosq-bench) · [Published results](https://gen740.github.io/hosq-bench/)

[MIT license](LICENSE)
