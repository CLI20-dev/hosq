// Reproduce with Glaze v8.3.0 or v9.1.0 and Apple Clang 21 (arm64), from the repo root:
//   clang++ -std=c++23 -I/path/to/glaze/include -Iinclude docs/benchmarks/whitepaper-glaze-hash.cc -o /tmp/key-check
//   /tmp/key-check
// Add -DTRY_GLAZE_READ -fsyntax-only to see Glaze's JSON reader diagnostic.

#include <cstdio>
#include <string>

#include <glaze/glaze.hpp>
#include <hosq/hosq.hh>
#include <hosq/json/fast_reader.hh>

struct Keys {
  int field_A{}, field_a{}, other_A{};
};

struct Control {
  int field_A{}, field_b{}, other_A{};
};

namespace t = hosq::types;
struct Schema {
  t::Try<t::Int64<"field_A">> first;
  t::Try<t::Int64<"field_a">> second;
  t::Try<t::Int64<"other_A">> third;
};

static_assert(glz::hash_info<Keys>.type == glz::hash_type::invalid);
static_assert(glz::hash_info<Control>.type != glz::hash_type::invalid);

int main() {
  std::string input = R"({"other_A":3,"field_a":2,"field_A":1})";
#ifdef TRY_GLAZE_READ
  Keys keys;
  return bool(glz::read_json(keys, input));
#else
  Schema record;
  auto error = hosq::decode_document_into<hosq::json::FastReader<>>(record, input);
  if (error || record.first->value() != 1 || record.second->value() != 2 ||
      record.third->value() != 3) return 1;

  Control control;
  std::string renamed = R"({"other_A":3,"field_b":2,"field_A":1})";
  if (glz::read_json(control, renamed) || control.field_A != 1 ||
      control.field_b != 2 || control.other_A != 3) return 1;

  std::puts("HOSQ decoded all three keys; Glaze decoded the renamed control.");
#endif
}
