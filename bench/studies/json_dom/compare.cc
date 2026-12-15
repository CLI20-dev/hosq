#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <numeric>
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

constexpr std::array labels{"hosq_owned",           "hosq_borrow",
                            "hosq_jit_owned",       "simd_fresh_pad",
                            "simd_reuse_pad",       "simd_fresh_unpad",
                            "simd_reuse_unpad",     "yyjson",
                            "hosq_reuse_owned",     "hosq_reuse_borrow",
                            "hosq_jit_reuse_owned", "simd_fresh_copy",
                            "simd_reuse_copy"};

[[gnu::noinline]] void escape(const void* p) {
  asm volatile("" : : "g"(p) : "memory");
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) return 2;
  std::ifstream f(argv[1], std::ios::binary);
  std::string input((std::istreambuf_iterator<char>(f)), {});
  if (input.empty()) return 2;
  auto padded_input = input + std::string(hosq::Document<>::padding_bytes, 0);
  auto borrowed = padded_input;
  std::string name(argv[2]);
  std::cout << std::setprecision(10);
  simdjson::padded_string padded(input);
  simdjson::dom::parser reused;

  auto reuse_buffer = padded_input;
  hosq::Document<> reuse_owned, reuse_borrow, reuse_jit;

  auto read_hosq = [&]<bool J>(hosq::Document<>& doc, std::string* buffer,
                               bool check, int k) {
    using Reader = hosq::json::Reader<hosq::json::ReaderOptions{.jit = J}>;
    using Writer = hosq::json::Writer<hosq::json::WriterOptions{.jit = J}>;
    if (buffer)
      doc.borrow(*buffer, input.size());
    else
      doc.assign(input);
    auto err = hosq::parse<Reader>(doc);
    if (err) {
      std::cerr << name << " hosq parse error\n";
      std::abort();
    }
    if (check) {
      std::string out;
      if (hosq::dump<Writer>(*doc, out)) std::abort();
      std::ofstream(name + "." + labels[k] + ".json") << out;
    } else
      escape(&*doc);
  };

  auto read_simd = [&](simdjson::dom::parser& p, bool check, int k) {
    simdjson::dom::element e;
    simdjson::error_code ec;
    if (k == 3 || k == 4)
      ec = p.parse(padded).get(e);
    else if (k == 5 || k == 6)
      ec = p.parse_unpadded(std::string_view(input)).get(e);
    else
      ec = p.parse(input.data(), input.size(), true).get(e);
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
      case 1:
      case 2: {
        hosq::Document<> doc;
        if (k == 2)
          read_hosq.template operator()<true>(doc, nullptr, check, k);
        else
          read_hosq.template operator()<false>(doc, k == 1 ? &borrowed : nullptr,
                                               check, k);
        break;
      }
      case 8:
        reuse_owned.reset();
        read_hosq.template operator()<false>(reuse_owned, nullptr, check, k);
        break;
      case 9:
        reuse_borrow.reset();
        read_hosq.template operator()<false>(reuse_borrow, &reuse_buffer, check,
                                             k);
        break;
      case 10:
        reuse_jit.reset();
        read_hosq.template operator()<true>(reuse_jit, nullptr, check, k);
        break;
      case 3:
      case 5:
      case 11: {
        simdjson::dom::parser p;
        read_simd(p, check, k);
        break;
      }
      case 4:
      case 6:
      case 12:
        read_simd(reused, check, k);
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

  std::array<int, labels.size()> order;
  std::iota(order.begin(), order.end(), 0);
  for (int k : order) run(k, true);
  // Verification can decode strings in place. End the loan before refilling.
  reuse_borrow.reset();
  reuse_buffer = borrowed = padded_input;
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
  reuse_borrow.reset();
  if (borrowed != padded_input || reuse_buffer != padded_input ||
      std::string_view(padded.data(), padded.size()) != input) {
    std::cerr << "input bytes changed in timed loop\n";
    return 8;
  }
}
