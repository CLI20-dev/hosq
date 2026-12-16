#pragma once

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

#include "hosq/hosq.hh"

namespace hosq_bench {

template <class R, class W, class Doc>
struct HosqCodec {
  using Writer = W;

  static auto read(std::string_view wire) -> hosq::Document<Doc> {
    hosq::Document<Doc> doc;
    doc.assign(wire);
    if (auto e = hosq::parse<R>(doc)) {
      std::cerr << e.detail << '\n';
      std::abort();
    }
    return doc;
  }

  static auto make_buffer() -> std::string { return {}; }

  static auto bytes(const std::string& out) -> std::string_view { return out; }

  static void write(const hosq::Document<Doc>& doc, std::string& out) {
    write(*doc, out);
  }

  static void write(const Doc& doc, std::string& out) {
    out.clear();
    if (auto error = hosq::dump<W>(doc, out)) {
      std::cerr << error.detail << '\n';
      std::abort();
    }
  }
};

}  // namespace hosq_bench
