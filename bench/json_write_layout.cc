#include <array>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <string_view>

#include "hosq.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/format/json/writer.hh"
#include "yyjson.hh"

namespace {

using Reader = hosq::json::Reader<>;
using Writer = hosq::json::Writer<>;
using H = hosq_bench::HosqCodec<Reader, Writer, hosq::Dom>;
using Y = hosq_bench::YyjsonCodec;

void check(bool ok) {
  if (!ok) {
    std::cerr << "JSON write failed or output bytes or addresses changed\n";
    std::exit(1);
  }
}

template <class Write>
double measure(Write write) {
  write();
  const auto start = std::clock();
  int count = 0;
  double elapsed;
  do {
    for (int i = 0; i < 8; ++i) write();
    count += 8;
    elapsed = double(std::clock() - start) / CLOCKS_PER_SEC;
  } while (elapsed < 0.015);
  return elapsed * 1e6 / count;
}

void run(const std::string& name) {
  std::ifstream file(
      std::string(HOSQ_BENCH_READ_DIR) + "/json/" + name + "/input.json",
      std::ios::binary);
  std::string wire(std::istreambuf_iterator<char>{file}, {});
  check(!wire.empty());
  auto dom = H::read(wire);
  auto yy = Y::read(wire);
  std::string reference;
  H::write(dom, reference);
  auto expected = Y::make_buffer();
  Y::write(yy, expected);

  std::string output;
  constexpr std::array offsets{0, 64, 128, 512, 4096, 16384, 32768, 49152};
  output.reserve(wire.size() * 5 / 4 + offsets.back() + 16384);
  auto* base = output.data();

  // Account for the yyjson pool header so both writers start at the same byte.
  auto pool = [&](int offset) {
    output.resize(output.capacity());
    yyjson_alc allocator{};
    check(
        yyjson_alc_pool_init(&allocator, base + offset, output.size() - offset));
    return allocator;
  };
  auto probe = pool(0);
  auto* first = static_cast<char*>(probe.malloc(probe.ctx, 1));
  check(first != nullptr);
  const auto header = first - base;
  constexpr int alignment = 16384;
  const int padding =
      (alignment - reinterpret_cast<std::uintptr_t>(first) % alignment) %
      alignment;
  for (int round = 0; round < 4; ++round) {
    for (int i = 0; i < int(offsets.size()); ++i) {
      const int offset = offsets[round % 2 ? offsets.size() - 1 - i : i];
      auto* dst = base + header + padding + offset;
      for (int side = 0; side < 2; ++side) {
        const bool use_hosq = side == round % 2;
        double us;
        if (use_hosq) {
          us = measure([&] {
            output.resize(dst - base);
            Writer writer(output);
            check(!hosq::dump(*dom, writer));
          });
          check(output.data() == base &&
                std::string_view(output).substr(dst - base) == reference);
        } else {
          auto allocator = pool(padding + offset);
          std::size_t size = 0;
          auto write = [&] {
            auto* bytes =
                yyjson_write_opts(yy.get(), 0, &allocator, &size, nullptr);
            check(bytes == dst);
            return bytes;
          };
          us = measure([&] { allocator.free(allocator.ctx, write()); });
          auto* bytes = write();
          check(std::string_view(bytes, size) == Y::bytes(expected));
          allocator.free(allocator.ctx, bytes);
        }
        std::cout << name << ',' << round << ',' << offset << ','
                  << (use_hosq ? "hosq" : "yyjson") << ',' << us << '\n';
      }
    }
  }
}

}  // namespace

int main() {
  std::cout << "case,round,offset,codec,write_us\n";
  run("long-unicode");
  run("long-ascii");
}
