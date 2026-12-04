#include "benchmark.hh"
#include "formats/bson.hh"
#include "formats/cbor.hh"
#include "formats/json.hh"
#include "formats/msgpack.hh"
#include "formats/toml.hh"
#include "formats/yaml.hh"

using namespace review;

template <class Format>
int run(const Plain<>& expected, const std::string_view producer,
        const bool reserved, const int loops, const std::string& file) {
  const auto h = to_hosq(expected);
  const auto g = to_glaze<typename Format::GlazeArray>(expected);
  auto write = [&](std::string& output) {
    if (producer == "hosq") return Format::WriteHosq(h, output);
    return !Format::WriteGlaze(g, output);
  };
  std::string out;
  if (reserved) out.reserve(8 * 1024 * 1024);
  if (!write(out)) return 3;
  if (producer == "hosq") {
    HosqDoc actual;
    if (Format::ReadHosq(actual, out) || !matches(actual, expected)) return 4;
  } else {
    Plain<> actual;
    if (Format::ReadGlaze(actual, out) || !matches(actual, expected)) return 5;
  }
  write_file(file, out);
  const auto bytes = out.size();
  const auto t = Clock::now();
  for (int i = 0; i < loops; ++i) {
    if (reserved) {
      out.clear();
      if (!write(out)) return 6;
      asm volatile("" : : "g"(out.data()) : "memory");
    } else {
      std::string temp;
      if (!write(temp)) return 7;
      asm volatile("" : : "g"(temp.data()) : "memory");
    }
  }
  const auto us =
      std::chrono::duration<double, std::micro>(Clock::now() - t).count() /
      loops;
  std::cout << bytes << ',' << us << '\n';
  return 0;
}

int main(int argc, char** argv) {
  if (argc != 7) return 2;
  const std::string_view format = argv[1];
  const std::string_view producer = argv[3];
  if (producer != "hosq" && producer != "glaze") return 2;
  const bool reserved = std::string_view(argv[4]) == "reserved";
  const auto loops = std::stoi(argv[5]);
  if (loops <= 0) return 2;
  Plain<> model;
  if (Json::ReadGlaze(model, read_file(argv[2]))) return 8;
  if (format == "json")
    return run<Json>(model, producer, reserved, loops, argv[6]);
  if (format == "yaml")
    return run<Yaml>(model, producer, reserved, loops, argv[6]);
  if (format == "toml")
    return run<Toml>(model, producer, reserved, loops, argv[6]);
  if (format == "bson")
    return run<Bson>(model, producer, reserved, loops, argv[6]);
  if (format == "cbor")
    return run<Cbor>(model, producer, reserved, loops, argv[6]);
  if (format == "cbor-packed")
    return run<CborPacked>(model, producer, reserved, loops, argv[6]);
  if (format == "msgpack")
    return run<Msgpack>(model, producer, reserved, loops, argv[6]);
  return 2;
}
