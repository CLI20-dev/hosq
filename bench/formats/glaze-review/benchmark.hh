#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <random>
#include <string>
#include <string_view>
#include <utility>

#include "fixture.hh"

namespace review {

using Clock = std::chrono::steady_clock;

[[noreturn]] void fail(std::string_view message) {
  std::cerr << message << '\n';
  std::exit(2);
}

auto read_file(const std::filesystem::path& p) -> std::string {
  std::ifstream in(p, std::ios::binary);
  if (!in) fail("Cannot read " + p.string());
  return {std::istreambuf_iterator<char>(in), {}};
}

void write_file(const std::filesystem::path& p, const std::string& bytes) {
  std::ofstream out(p, std::ios::binary);
  out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  if (!out) fail("Cannot write " + p.string());
}

template <class F>
auto time_us(F&& run, int iters) -> double {
  const auto start = Clock::now();
  for (int i = 0; i < iters; ++i) run();
  return std::chrono::duration<double, std::micro>(Clock::now() - start)
             .count() /
         iters;
}

template <class Left, class Right>
void measure(std::string_view format, std::string_view mode, std::size_t hb,
             std::size_t gb, int rounds, std::uint32_t seed, Left&& left,
             Right&& right) {
  for (int i = 0; i < 4; ++i) {
    left();
    right();
  }
  const double slower = std::max(time_us(left, 2), time_us(right, 2));
  const int iters =
      std::clamp(static_cast<int>(12000.0 / std::max(slower, 0.1)), 2, 3000);
  std::mt19937 gen(seed);
  unsigned h_first = 0;
  for (int pass = 0; pass < rounds; ++pass) {
    if ((pass % 2) == 0)
      h_first = gen() & 1u;
    else
      h_first ^= 1u;
    double h = 0, g = 0;
    if (h_first) {
      h = time_us(left, iters);
      g = time_us(right, iters);
    } else {
      g = time_us(right, iters);
      h = time_us(left, iters);
    }
    std::cout << format << ',' << mode << ',' << pass << ','
              << (h_first ? "HG" : "GH") << ',' << iters << ',' << hb << ','
              << gb << ',' << h << ',' << g << '\n';
  }
}

template <class Format>
void compare(const std::string& input, const Plain<>& oracle,
             const std::filesystem::path& dest, int rounds, unsigned seed) {
  constexpr auto format = Format::kName;
  using GDoc = Plain<>;
  const HosqDoc h_in = to_hosq(oracle);
  const auto g_in = to_glaze<typename Format::GlazeArray>(oracle);
  auto hread = [](HosqDoc& value, const std::string& bytes) {
    return !Format::ReadHosq(value, bytes);
  };
  auto hwrite = [&](std::string& bytes) {
    return Format::WriteHosq(h_in, bytes);
  };
  auto gread = [](GDoc& value, const std::string& bytes) {
    const auto error = Format::ReadGlaze(value, bytes);
    return !error &&
           (!Format::kRequireCompleteFrame || error.count == bytes.size());
  };
  auto gwrite = [&](std::string& bytes) {
    return !Format::WriteGlaze(g_in, bytes);
  };
  auto verify = [&](const std::string& bytes) {
    HosqDoc h;
    GDoc g;
    return std::pair(hread(h, bytes) && matches(h, oracle),
                     gread(g, bytes) && matches(g, oracle));
  };
  std::string h_bytes, g_bytes;
  const auto [h_input_ok, g_input_ok] = verify(input);
  if (!h_input_ok || !g_input_ok)
    fail(std::string(format) + " common input mismatch HOSQ=" +
         std::to_string(h_input_ok) + " Glaze=" + std::to_string(g_input_ok));
  if (!hwrite(h_bytes) || !gwrite(g_bytes)) fail("encode failed");
  std::filesystem::create_directories(dest);
  const auto extension = std::string(Format::kExtension);
  write_file(dest / ("hosq." + extension), h_bytes);
  write_file(dest / ("glaze." + extension), g_bytes);
  // Cross-acceptance is a separate observation; independent Python checks
  // each output before the runner marks the case verified.
  const auto [hh, gh] = verify(h_bytes);
  const auto [hg, gg] = verify(g_bytes);
  std::ofstream cross(dest / "compatibility.csv");
  cross << "producer,hosq_equal,glaze_equal\n"
        << "hosq," << hh << ',' << gh << '\n'
        << "glaze," << hg << ',' << gg << '\n';
  if (!hh || !gg) fail(std::string(format) + " self-encoded result mismatch");
  measure(
      format, "read-fresh", input.size(), input.size(), rounds, seed,
      [&] {
        HosqDoc out;
        if (!hread(out, input)) std::abort();
        asm volatile("" : : "g"(&out) : "memory");
      },
      [&] {
        GDoc out;
        if (!gread(out, input)) std::abort();
        asm volatile("" : : "g"(&out) : "memory");
      });
  measure(
      format, "write-fresh", h_bytes.size(), g_bytes.size(), rounds, seed + 1,
      [&] {
        std::string out;
        if (!hwrite(out)) std::abort();
        asm volatile("" : : "g"(out.data()) : "memory");
      },
      [&] {
        std::string out;
        if (!gwrite(out)) std::abort();
        asm volatile("" : : "g"(out.data()) : "memory");
      });
  std::string h_buffer, g_buffer;
  const auto capacity = std::max(h_bytes.size(), g_bytes.size()) + 4096;
  h_buffer.reserve(capacity);
  g_buffer.reserve(capacity);
  measure(
      format, "write-reserved", h_bytes.size(), g_bytes.size(), rounds, seed + 2,
      [&] {
        h_buffer.clear();
        if (!hwrite(h_buffer)) std::abort();
        asm volatile("" : : "g"(h_buffer.data()) : "memory");
      },
      [&] {
        g_buffer.clear();
        if (!gwrite(g_buffer)) std::abort();
        asm volatile("" : : "g"(g_buffer.data()) : "memory");
      });
  if (h_buffer != h_bytes || g_buffer != g_bytes) fail("unstable writer bytes");
}

template <class Format>
void probe(const std::string& input) {
  HosqDoc h;
  Plain<> g;
  const auto he = Format::ReadHosq(h, input);
  const auto ge = Format::ReadGlaze(g, input);
  std::cout << (!he) << ',' << static_cast<int>(he.code) << ',' << he.offset
            << ',' << (!ge) << ',' << static_cast<int>(ge.ec) << ',' << ge.count
            << ','
            << (!ge &&
                (!Format::kRequireCompleteFrame || ge.count == input.size()))
            << '\n';
}

}  // namespace review
