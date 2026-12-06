#include "benchmark.hh"
#include "formats/bson.hh"
#include "formats/cbor.hh"
#include "formats/json.hh"
#include "formats/msgpack.hh"
#include "formats/toml.hh"
#include "formats/yaml.hh"

namespace review {

template <class... Formats, class Run>
bool Dispatch(std::string_view name, Run&& run) {
  return (
      (name == Formats::kName && (run.template operator()<Formats>(), true)) ||
      ...);
}

}  // namespace review

int main(int argc, char** argv) {
  using namespace review;
  if (argc == 4 && std::string_view(argv[1]) == "--probe") {
    const auto input = read_file(argv[3]);
    if (!Dispatch<Json, Bson, Cbor, Msgpack, Toml, Yaml>(
            argv[2], [&]<class Format> { probe<Format>(input); })) {
      fail("unknown probe format");
    }
    return 0;
  }
  if (argc != 7)
    fail("compare FORMAT INPUT ORACLE_JSON OUTPUT_DIR EVEN_ROUNDS SEED");
  const std::string_view format = argv[1];
  const std::string input = read_file(argv[2]);
  const int rounds = std::stoi(argv[5]);
  if (rounds < 2 || rounds > 200 || (rounds % 2) != 0)
    fail("invalid round count");
  const auto seed = static_cast<std::uint32_t>(std::stoul(argv[6]));
  Plain<> oracle;
  if (Json::ReadGlaze(oracle, read_file(argv[3])))
    fail("invalid independent oracle");
  std::cout << "format,mode,pair,order,iterations,hosq_bytes,glaze_bytes,hosq_"
               "us,glaze_us\n";
  if (!Dispatch<Json, Bson, Cbor, CborPacked, Msgpack, Toml, Yaml>(
          format, [&]<class Format> {
            compare<Format>(input, oracle, argv[4], rounds, seed);
          })) {
    fail("unknown format");
  }
}
