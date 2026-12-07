#pragma once

#include <cstdint>
#include <cstdlib>
#include <glaze.hh>
#include <glaze/msgpack.hpp>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace hosq_bench::read_msgpack::escaped_text {

struct GlazeRecord {
  std::uint64_t id = 0;
  std::string name;
  std::int64_t count = 0;
  double ratio = 0.0;
  bool active = false;
  std::vector<std::int64_t> scores;
  std::vector<double> samples;
};

struct GlazeDocument {
  std::vector<GlazeRecord> records;
};

template <class Document>
struct GlazeReader : GlazeCodec<glz::MSGPACK, Document> {
  static auto read(std::string_view wire) -> Document {
    Document doc;
    if (auto error = glz::read<GlazeReader::options>(doc, wire)) {
      std::cerr << glz::format_error(error, wire) << '\n';
      std::abort();
    }
    return doc;
  }
};

}  // namespace hosq_bench::read_msgpack::escaped_text
