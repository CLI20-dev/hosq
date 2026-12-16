#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <random>
#include <string>
#include <vector>

#include "hosq/document.hh"
#include "hosq/format/bson/reader.hh"
#include "hosq/format/cbor/reader.hh"
#include "hosq/format/flexbuffers/reader.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/format/msgpack/reader.hh"
#include "hosq/format/toml/reader.hh"
#include "hosq/format/yaml/reader.hh"

namespace {

using namespace hosq;

template <class R>
void run(std::string fmt, const std::string& name, int round) {
  const char* root = std::getenv("HOSQ_BENCH_READ_DIR");
  auto file =
      std::string(root ? root : "build/bench/read") + "/" + fmt + "/" + name + "/input." + fmt;
  std::ifstream f(file, std::ios::binary);
  if (!f) {
    std::cerr << file << " missing. See bench/README.md for input generation.\n";
    std::exit(2);
  }
  std::string data((std::istreambuf_iterator<char>(f)), {});
  Document<> d;
  d.assign(data);
  if (auto e = parse<R>(d)) {
    std::cerr << file << " " << e.detail << " " << e.offset << "\n";
    std::exit(2);
  }
  std::string check;
  if (auto e = dump<json::Writer<>>(*d, check)) {
    std::cerr << file << " " << e.detail << "\n";
    std::exit(2);
  }
  std::uint64_t hash = 14695981039346656037ULL;
  for (unsigned char c : check) hash = (hash ^ c) * 1099511628211ULL;
  if (data.empty()) std::abort();
  int n = std::clamp(static_cast<int>(2000000 / data.size()), 3, 1000);
  for (bool reuse : {false, true}) {
    auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < n; ++i) {
      Document<> local;
      auto& doc = reuse ? d : local;
      if (reuse) doc.reset();
      doc.assign(data);
      if (parse<R>(doc)) std::abort();
      asm volatile("" ::"r"(&*doc) : "memory");
    }
    auto t =
        std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() /
        n;
    std::cout << round << "," << fmt << "," << name << "," << reuse << "," << data.size() << ","
              << hash << "," << n << "," << t << "\n";
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  int r = std::stoi(argv[1]);
  std::mt19937 gen(r);
  std::vector<std::string> names = {"mixed-types",   "service-config", "translation-map",
                                    "long-unicode",  "station-window", "order-ledger",
                                    "route-network", "escaped-text",   "sparse-short",
                                    "long-ascii",    "long-mixed64",   "long-escaped"};
  std::shuffle(names.begin(), names.end(), gen);
  for (auto& name : names) {
    run<hosq::cbor::Reader<>>("cbor", name, r);
    run<hosq::bson::Reader<>>("bson", name, r);
    run<hosq::msgpack::Reader<>>("msgpack", name, r);
    run<hosq::flexbuffers::Reader<>>("flexbuffers", name, r);
    run<hosq::yaml::Reader<>>("yaml", name, r);
    run<hosq::toml::Reader<>>("toml", name, r);
    run<hosq::json::Reader<>>("json", name, r);
  }
}
