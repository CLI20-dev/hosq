#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <random>
#include <string>
#include <string_view>

#include "hosq/format/json/reader.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/hosq.hh"
#include "simdjson.h"
#include "yyjson.h"

#ifndef HOSQ_JSON_DOM_NATIVE_KEYS
#error "Build with native JSON DOM JIT support for the JIT comparison"
#endif

namespace {

constexpr std::array labels{
    "hosq_owned",     "hosq_borrow",      "hosq_jit_owned",   "simd_fresh_pad",
    "simd_reuse_pad", "simd_fresh_unpad", "simd_reuse_unpad", "yyjson"};

[[gnu::noinline]] void escape(const void* p) {
  asm volatile("" : : "g"(p) : "memory");
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) return 2;
  std::ifstream f(argv[1], std::ios::binary);
  std::string input((std::istreambuf_iterator<char>(f)), {});
  if (input.empty()) return 2;
  std::string borrowed(input);
  std::string name(argv[2]);
  std::cout << std::setprecision(10);
  simdjson::padded_string padded(input);
  simdjson::dom::parser reused;

  auto read_hosq = [&]<bool J>(bool borrow, bool check, int k) {
    using Reader = hosq::json::Reader<hosq::json::ReaderOptions{.jit = J}>;
    using Writer = hosq::json::Writer<hosq::json::WriterOptions{.jit = J}>;
    hosq::Dom doc;
    auto err = borrow
                   ? hosq::parse<Reader>(doc, borrowed.data(), borrowed.size())
                   : hosq::parse<Reader>(doc, std::string_view(input));
    if (err) {
      std::cerr << name << " hosq parse error\n";
      std::abort();
    }
    if (check) {
      std::string out;
      if (hosq::dump<Writer>(doc, out)) std::abort();
      std::ofstream(name + "." + labels[k] + ".json") << out;
    } else
      escape(&doc);
  };

  auto read_simd = [&](simdjson::dom::parser& p, bool pad, bool check, int k) {
    simdjson::dom::element e;
    auto ec = pad ? p.parse(padded).get(e)
                  : p.parse_unpadded(std::string_view(input)).get(e);
    if (ec) {
      std::cerr << name << " simd parse error " << ec << "\n";
      std::abort();
    }
    if (check)
      std::ofstream(name + "." + labels[k] + ".json") << simdjson::minify(e);
    else
      escape(&e);
  };

  auto run = [&](int k, bool check) {
    switch (k) {
      case 0:
        read_hosq.template operator()<false>(false, check, k);
        break;
      case 1:
        read_hosq.template operator()<false>(true, check, k);
        break;
      case 2:
        read_hosq.template operator()<true>(false, check, k);
        break;
      case 3:
      case 5: {
        simdjson::dom::parser p;
        read_simd(p, k == 3, check, k);
        break;
      }
      case 4:
      case 6:
        read_simd(reused, k == 4, check, k);
        break;
      case 7: {
        auto* y = yyjson_read(input.data(), input.size(), 0);
        if (!y) std::abort();
        if (check) {
          size_t len{};
          auto* out = yyjson_write(y, 0, &len);
          if (!out) std::abort();
          std::ofstream(name + "." + labels[k] + ".json").write(out, len);
          free(out);
        } else
          escape(y);
        yyjson_doc_free(y);
        break;
      }
    }
  };

  std::array order{0, 1, 2, 3, 4, 5, 6, 7};
  static_assert(order.size() == labels.size());
  for (int k : order) run(k, true);
  borrowed = input;  // verification dump can decode strings in-place; timing
                     // does not access them
  int loops = std::clamp(int(24000000 / input.size()), 24, 4000);
  for (int k : order)
    for (int j = 0; j < loops / 2; j++) run(k, false);

  std::mt19937 rng(504);
  for (int b = 0; b < 15; b++) {
    std::shuffle(order.begin(), order.end(), rng);
    for (int k : order) {
      auto t = std::chrono::steady_clock::now();
      for (int j = 0; j < loops; j++) run(k, false);
      auto us = std::chrono::duration<double, std::micro>(
                    std::chrono::steady_clock::now() - t)
                    .count() /
                loops;
      std::cout << name << "," << input.size() << "," << b << "," << loops << ","
                << labels[k] << "," << us << "\n";
    }
  }
  if (borrowed != input ||
      std::string_view(padded.data(), padded.size()) != input) {
    std::cerr << "input bytes changed in timed loop\n";
    return 8;
  }
}
