#pragma once

#include "verify/libbson.hh"

namespace hosq_bench::read_bson::long_unicode {

using bson_bench::BsonView;

struct NativeReader : bson_bench::LibbsonReader {
  static auto read(std::string_view wire) -> BsonView { return BsonView(wire); }
};

}  // namespace hosq_bench::read_bson::long_unicode
