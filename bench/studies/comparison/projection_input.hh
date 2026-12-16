#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <random>
#include <string>
#include <utility>

namespace comparison {

inline auto make_records(std::size_t rows, bool shuffle = false,
                         bool pretty = false) -> std::string {
  std::string json{"["};
  json.reserve(rows * 112);
  std::mt19937_64 generator{0x8f3c5a1d7b9246e0ULL};
  std::mt19937_64 order_generator{0x21d4a76cb985e30fULL};
  for (std::size_t i = 0; i < rows; ++i) {
    if (i != 0) json.push_back(',');
    const auto id = generator();
    const auto name = generator();
    const auto count = generator();
    const auto ratio = generator() % 100'000'000 / 100.0;
    const auto ok = (generator() & 1) != 0;
    std::array<std::uint64_t, 4> values{};
    for (auto& value : values) value = generator();

    std::array<std::string, 6> payload_members{
        R"("name":"record-)" + std::to_string(name) + '"',
        R"("count":)" + std::to_string(count),
        R"("ratio":)" + std::to_string(ratio),
        std::string{R"("ok":)"} + (ok ? "true" : "false"),
        R"("none":null)",
        R"("values":[)" + std::to_string(values[0]) + ',' +
            std::to_string(values[1]) + ',' + std::to_string(values[2]) + ',' +
            std::to_string(values[3]) + ']',
    };
    if (shuffle)
      std::shuffle(payload_members.begin(), payload_members.end(),
                   order_generator);

    std::string payload{"\"payload\":{"};
    for (std::size_t member = 0; member < payload_members.size(); ++member) {
      if (member != 0) payload.push_back(',');
      payload += payload_members[member];
    }
    payload.push_back('}');

    std::array<std::string, 2> record_members{R"("id":)" + std::to_string(id),
                                              std::move(payload)};
    if (shuffle && (order_generator() & 1) != 0)
      std::swap(record_members[0], record_members[1]);

    json.push_back('{');
    json += record_members[0];
    json.push_back(',');
    json += record_members[1];
    json.push_back('}');
  }
  json.push_back(']');
  if (!pretty) return json;

  // Generated strings contain only letters, digits and hyphens. Preserve the
  // exact numeric spellings and key order while inserting whitespace.
  std::string out;
  std::size_t indent = 0;
  for (char c : json) {
    if (c == '}' || c == ']') {
      indent -= 4;
      out += '\n';
      out.append(indent, ' ');
    }
    out += c;
    if (c == ':') out += ' ';
    if (c == '[' || c == '{') indent += 4;
    if (c == ',' || c == '[' || c == '{') {
      out += '\n';
      out.append(indent, ' ');
    }
  }
  return out;
}

inline auto projection_input() -> std::string {
#ifdef HOSQ_BENCH_SHUFFLED_INPUT
  constexpr bool shuffled = true;
#else
  constexpr bool shuffled = false;
#endif
#ifdef HOSQ_BENCH_PRETTY_INPUT
  constexpr bool pretty = true;
#else
  constexpr bool pretty = false;
#endif
  return make_records(2048, shuffled, pretty);
}

}  // namespace comparison
