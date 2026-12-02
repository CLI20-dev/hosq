// Reproduce with Glaze v8.3.0 or v9.1.0 and Apple Clang 21 (arm64), from the repo root:
//   clang++ -std=c++23 -I/path/to/glaze/include -Iinclude docs/benchmarks/whitepaper-glaze-hash.cc -o /tmp/key-check
//   /tmp/key-check
// Add -DTRY_GLAZE_READ -fsyntax-only to see Glaze's JSON reader diagnostic.

#include <cstdio>
#include <string>
#include <string_view>

#include <glaze/glaze.hpp>
#include <hosq/hosq.hh>
#include <hosq/json/fast_reader.hh>

struct Keys {
  int restart{}, rebuild{}, rebuilt{};
};

struct Control {
  int cat{}, cut{}, cup{};
};

namespace t = hosq::types;
struct Schema {
  t::Try<t::Int64<"restart">> first;
  t::Try<t::Int64<"rebuild">> second;
  t::Try<t::Int64<"rebuilt">> third;
};

static_assert(glz::hash_info<Keys>.type == glz::hash_type::invalid);
static_assert(glz::hash_info<Control>.type == glz::hash_type::full_flat);

int main() {
  std::string input = R"({"rebuilt":3,"rebuild":2,"restart":1})";
#ifdef TRY_GLAZE_READ
  Keys keys;
  return bool(glz::read_json(keys, input));
#else
  constexpr auto buckets = glz::bucket_size(glz::hash_type::full_flat, 3);
  for (auto seed : glz::primes_64) {
    auto bucket = [seed](std::string_view word) {
      return glz::full_hash_impl(word, seed, 7, 7) % buckets;
    };
    if (bucket("rebuild") != bucket("rebuilt")) return 1;
  }

  Schema record;
  auto error = hosq::decode_document_into<hosq::json::FastReader<>>(record, input);
  if (error || record.first->value() != 1 || record.second->value() != 2 ||
      record.third->value() != 3) return 1;

  Control control;
  std::string short_keys = R"({"cup":3,"cut":2,"cat":1})";
  if (glz::read_json(control, short_keys) || control.cat != 1 ||
      control.cut != 2 || control.cup != 3) return 1;

  std::puts("HOSQ decoded restart, rebuild, rebuilt; Glaze decoded cat, cut, cup.");
#endif
}
