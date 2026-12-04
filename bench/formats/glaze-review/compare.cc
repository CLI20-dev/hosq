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
#include <vector>

#include <glaze/bson.hpp>
#include <glaze/cbor.hpp>
#include <glaze/json.hpp>
#include <glaze/msgpack.hpp>
#include <glaze/toml.hpp>
#include <glaze/yaml.hpp>
#include "hosq/bson/reader.hh"
#include "hosq/bson/writer.hh"
#include "hosq/cbor/reader.hh"
#include "hosq/cbor/writer.hh"
#include "hosq/hosq.hh"
#include "hosq/json/compact_writer.hh"
#include "hosq/json/fast_reader.hh"
#include "hosq/msgpack/reader.hh"
#include "hosq/msgpack/writer.hh"
#include "hosq/toml/reader.hh"
#include "hosq/toml/writer.hh"
#include "hosq/yaml/reader.hh"
#include "hosq/yaml/writer.hh"

namespace review {
using Clock = std::chrono::steady_clock;
namespace t = hosq::types;
#if defined(HOSQ_REVIEW_INT64)
using Int = std::int64_t;
#else
using Int = std::int32_t;
#endif
using Integers = std::vector<Int>;

// Keeps the same owned vector representation. Hiding data() is necessary
// for Glaze's writer to emit ordinary CBOR arrays instead of RFC 8746 tags.
class OrdinaryCborArray {
 public:
  using value_type = Int;
  auto begin() { return items_.begin(); }
  auto end() { return items_.end(); }
  auto begin() const { return items_.begin(); }
  auto end() const { return items_.end(); }
  auto size() const { return items_.size(); }
  auto operator[](std::size_t i) -> Int& { return items_[i]; }
  void resize(std::size_t n) { items_.resize(n); }
  void push_back(Int x) { items_.push_back(x); }
  void assign(const Integers& a) { items_ = a; }

 private:
  Integers items_;
};
template <class A = Integers>
struct PlainRow {
  Int id;
  bool enabled;
  double value;
  std::string label;
  A readings;
};
template <class A = Integers>
struct Plain {
  std::string version;
  std::vector<PlainRow<A>> rows;
};
struct HosqRow {
  t::Try<t::Int<"id", Int>> id;
  t::Try<t::Bool<"enabled">> enabled;
  using Number = hosq::Elem<hosq::scan::scalar | hosq::decode::number<double> |
                               hosq::store::assign, hosq::encode::value>;
  t::Try<t::Field<"value", Number>> value;
  t::Try<t::String<"label">> label;
  t::Try<t::Array<"readings", t::value::Int<Int>>> readings;
};
struct HosqDoc {
  t::Try<t::String<"version">> version;
  using Items = hosq::Elem<hosq::scan::array |
                               hosq::decode::collect<hosq::scan::object |
                                                     hosq::decode::to<HosqRow>> |
                               hosq::store::assign, hosq::encode::value>;
  t::Try<hosq::Entry<hosq::Key<"rows">, Items>> rows;
};
struct JsonReadOpts : glz::opts {
  bool validate_trailing_whitespace = true;
};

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
auto to_hosq(const Plain<>& doc) -> HosqDoc {
  HosqDoc out;
  *out.version = doc.version;
  auto& rows = *out.rows;
  rows.reserve(doc.rows.size());
  for (const auto& r : doc.rows) {
    auto& row = rows.emplace_back();
    *row.id = r.id;
    *row.enabled = r.enabled;
    *row.value = r.value;
    *row.label = r.label;
    *row.readings = r.readings;
  }
  return out;
}
template <class A>
auto to_glaze(const Plain<>& doc) -> Plain<A> {
  if constexpr (std::same_as<A, Integers>) {
    return doc;
  } else {
    Plain<A> out{doc.version, {}};
    out.rows.reserve(doc.rows.size());
    for (const auto& r : doc.rows) {
      auto& row = out.rows.emplace_back(
          PlainRow<A>{r.id, r.enabled, r.value, r.label, {}});
      row.readings.assign(r.readings);
    }
    return out;
  }
}
template <class A>
auto matches(const Plain<A>& actual, const Plain<>& expected) -> bool {
  if (actual.version != expected.version || actual.rows.size() != expected.rows.size())
    return false;
  for (std::size_t i = 0; i < expected.rows.size(); ++i) {
    const auto& a = actual.rows[i];
    const auto& e = expected.rows[i];
    if (a.id != e.id || a.enabled != e.enabled || a.value != e.value ||
        a.label != e.label ||
        !std::equal(a.readings.begin(), a.readings.end(),
                    e.readings.begin(), e.readings.end()))
      return false;
  }
  return true;
}
auto matches(const HosqDoc& actual, const Plain<>& expected) -> bool {
  if (*actual.version != expected.version ||
      actual.rows->size() != expected.rows.size())
    return false;
  for (std::size_t i = 0; i < expected.rows.size(); ++i) {
    const auto& a = (*actual.rows)[i];
    const auto& e = expected.rows[i];
    if (*a.id != e.id || *a.enabled != e.enabled || *a.value != e.value ||
        *a.label != e.label || !*a.readings || a.readings->value() != e.readings)
      return false;
  }
  return true;
}
template <class F>
auto time_us(F&& run, int iters) -> double {
  const auto start = Clock::now();
  for (int i = 0; i < iters; ++i) run();
  return std::chrono::duration<double, std::micro>(Clock::now() - start)
             .count() / iters;
}
template <class Left, class Right>
void measure(std::string_view format, std::string_view mode,
             std::size_t hb, std::size_t gb, int rounds, std::uint32_t seed,
             Left&& left, Right&& right) {
  for (int i = 0; i < 4; ++i) { left(); right(); }
  const double slower = std::max(time_us(left, 2), time_us(right, 2));
  const int iters = std::clamp(static_cast<int>(12000.0 / std::max(slower, 0.1)), 2, 3000);
  std::mt19937 gen(seed);
  unsigned h_first = 0;
  for (int pass = 0; pass < rounds; ++pass) {
    if ((pass % 2) == 0) h_first = gen() & 1u;
    else h_first ^= 1u;
    double h = 0, g = 0;
    if (h_first) { h = time_us(left, iters); g = time_us(right, iters); }
    else { g = time_us(right, iters); h = time_us(left, iters); }
    std::cout << format << ',' << mode << ',' << pass << ','
              << (h_first ? "HG" : "GH") << ',' << iters << ','
              << hb << ',' << gb << ',' << h << ',' << g << '\n';
  }
}
template <class R, class W, class Read, class Write, class A = Integers>
void compare(std::string_view format, const std::string& input, const Plain<>& oracle,
             const std::filesystem::path& dest, int rounds, unsigned seed,
             Read read, Write write) {
  using GDoc = Plain<>;
  const HosqDoc h_in = to_hosq(oracle);
  const auto g_in = to_glaze<A>(oracle);
  auto hread = [&](HosqDoc& value, const std::string& bytes) {
    return !hosq::decode_document_into<R>(value, bytes);
  };
  auto hwrite = [&](std::string& bytes) {
    W writer(bytes);
    return hosq::encode_into(h_in, writer);
  };
  auto gread = [&](GDoc& value, const std::string& bytes) {
    const auto e = read(value, bytes);
    if (e) return false;
    // Binary readers report consumed bytes; require the complete frame here.
    return (format != "bson" && format != "cbor" && format != "cbor-packed" && format != "msgpack") ||
           e.count == bytes.size();
  };
  auto gwrite = [&](std::string& bytes) { return !write(g_in, bytes); };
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
  const auto extension = std::string(format == "cbor-packed" ? "cbor" : format);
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
  measure(format, "read-fresh", input.size(), input.size(), rounds, seed,
          [&] {
            HosqDoc out;
            if (!hread(out, input)) std::abort();
            asm volatile("" : : "g"(&out) : "memory");
          }, [&] {
            GDoc out;
            if (!gread(out, input)) std::abort();
            asm volatile("" : : "g"(&out) : "memory");
          });
  measure(format, "write-fresh", h_bytes.size(), g_bytes.size(), rounds, seed + 1,
          [&] {
            std::string out;
            if (!hwrite(out)) std::abort();
            asm volatile("" : : "g"(out.data()) : "memory");
          }, [&] {
            std::string out;
            if (!gwrite(out)) std::abort();
            asm volatile("" : : "g"(out.data()) : "memory");
          });
  std::string h_buffer, g_buffer;
  const auto capacity = std::max(h_bytes.size(), g_bytes.size()) + 4096;
  h_buffer.reserve(capacity);
  g_buffer.reserve(capacity);
  measure(format, "write-reserved", h_bytes.size(), g_bytes.size(), rounds, seed + 2,
          [&] {
            h_buffer.clear();
            if (!hwrite(h_buffer)) std::abort();
            asm volatile("" : : "g"(h_buffer.data()) : "memory");
          }, [&] {
            g_buffer.clear();
            if (!gwrite(g_buffer)) std::abort();
            asm volatile("" : : "g"(g_buffer.data()) : "memory");
          });
  if (h_buffer != h_bytes || g_buffer != g_bytes) fail("unstable writer bytes");
}
template <class R, class Read>
void probe(std::string_view format, const std::string& input, Read read) {
  HosqDoc h;
  Plain<> g;
  const auto he = hosq::decode_document_into<R>(h, input);
  const auto ge = read(g, input);
  const bool binary = format == "bson" || format == "cbor" || format == "msgpack";
  std::cout << (!he) << ',' << static_cast<int>(he.code) << ',' << he.offset
            << ',' << (!ge) << ',' << static_cast<int>(ge.ec) << ',' << ge.count
            << ',' << (!ge && (!binary || ge.count == input.size())) << '\n';
}
}  // namespace review

int main(int argc, char** argv) {
  using namespace review;
  if (argc == 4 && std::string_view(argv[1]) == "--probe") {
    const std::string_view format = argv[2];
    const auto input = read_file(argv[3]);
    if (format == "json") {
      probe<hosq::json::FastReader<>>(format, input,
          [](auto& d, const auto& b) { return glz::read<JsonReadOpts{}>(d, b); });
      return 0;
    }
#define PROBE(F, R) if (format == #F) { \
      probe<R>(format, input, [](auto& d, const auto& b) { return glz::read_##F(d, b); }); \
      return 0; \
    }
    PROBE(bson, hosq::bson::Reader<>)
    PROBE(cbor, hosq::cbor::Reader<>)
    PROBE(msgpack, hosq::msgpack::Reader<>)
    PROBE(toml, hosq::toml::Reader<>)
    PROBE(yaml, hosq::yaml::Reader<>)
#undef PROBE
    fail("unknown probe format");
  }
  if (argc != 7) fail("compare FORMAT INPUT ORACLE_JSON OUTPUT_DIR EVEN_ROUNDS SEED");
  const std::string_view format = argv[1];
  const std::string input = read_file(argv[2]);
  const int rounds = std::stoi(argv[5]);
  if (rounds < 2 || rounds > 200 || (rounds % 2) != 0) fail("invalid round count");
  const auto seed = static_cast<std::uint32_t>(std::stoul(argv[6]));
  Plain<> oracle;
  if (glz::read<JsonReadOpts{}>(oracle, read_file(argv[3]))) fail("invalid independent oracle");
  std::cout << "format,mode,pair,order,iterations,hosq_bytes,glaze_bytes,hosq_us,glaze_us\n";
#define GO(F, R, W)                                                           \
  if (format == #F) {                                                         \
    compare<R, W>(format, input, oracle, argv[4], rounds, seed,                 \
       [](auto& d, const auto& b) { return glz::read_##F(d, b); },               \
       [](const auto& d, auto& b) { return glz::write_##F(d, b); });             \
    return 0;                                                                 \
  }
  if (format == "json") {
    compare<hosq::json::FastReader<>, hosq::json::CompactWriter<>>(
        format, input, oracle, argv[4], rounds, seed,
        [](auto& d, const auto& b) { return glz::read<JsonReadOpts{}>(d, b); },
        [](const auto& d, auto& b) { return glz::write_json(d, b); });
    return 0;
  }
  if (format == "cbor-packed") {
    compare<hosq::cbor::Reader<>, hosq::cbor::Writer<>>(
        format, input, oracle, argv[4], rounds, seed,
        [](auto& d, const auto& b) { return glz::read_cbor(d, b); },
        [](const auto& d, auto& b) { return glz::write_cbor(d, b); });
    return 0;
  }
  if (format == "cbor") {
    compare<hosq::cbor::Reader<>, hosq::cbor::Writer<>,
            decltype([](auto& d, const auto& b) { return glz::read_cbor(d, b); }),
            decltype([](const auto& d, auto& b) { return glz::write_cbor(d, b); }),
            OrdinaryCborArray>(format, input, oracle, argv[4], rounds, seed, {}, {});
    return 0;
  }
  GO(bson, hosq::bson::Reader<>, hosq::bson::Writer<>)
  GO(msgpack, hosq::msgpack::Reader<>, hosq::msgpack::Writer<>)
  GO(toml, hosq::toml::Reader<>, hosq::toml::Writer<>)
  GO(yaml, hosq::yaml::Reader<>, hosq::yaml::Writer<>)
#undef GO
  fail("unknown format");
}
