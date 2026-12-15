#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <new>
#include <string>
#include <string_view>
#include <utility>

#include "hosq/format/bson/reader.hh"
#include "hosq/format/bson/writer.hh"
#include "hosq/format/cbor/reader.hh"
#include "hosq/format/cbor/writer.hh"
#include "hosq/format/flexbuffers/reader.hh"
#include "hosq/format/flexbuffers/writer.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/format/msgpack/reader.hh"
#include "hosq/format/msgpack/writer.hh"
#include "hosq/hosq.hh"

namespace {

struct AllocationCounter {
  bool counting = false;
  std::size_t allocations = 0;
};

auto counter() noexcept -> AllocationCounter& {
  static AllocationCounter state;
  return state;
}

auto allocate(std::size_t size) -> void* {
  if (counter().counting) ++counter().allocations;
  // The replacement operator new must allocate without calling itself.
  // NOLINTNEXTLINE(cppcoreguidelines-no-malloc)
  if (auto* p = std::malloc(size == 0 ? 1 : size)) return p;
  throw std::bad_alloc{};
}

}  // namespace

// Only this standalone executable overrides allocation. Inputs and outputs
// are set up before counting, with no warm-up of the Reader being tested.
auto operator new(std::size_t size) -> void* { return allocate(size); }

auto operator new[](std::size_t size) -> void* { return allocate(size); }

void operator delete(void* p) noexcept {
  // Match allocate() in the replacement global new.
  // NOLINTNEXTLINE(cppcoreguidelines-no-malloc)
  std::free(p);
}

void operator delete[](void* p) noexcept { ::operator delete(p); }

void operator delete(void* p, std::size_t) noexcept { ::operator delete(p); }

void operator delete[](void* p, std::size_t) noexcept { ::operator delete(p); }

namespace {

using namespace hosq;

void check(bool good, const char* label) {
  if (!good) {
    std::cerr << label << " (allocations: " << counter().allocations << ")\n";
    std::abort();
  }
}

template <class Run>
auto count_allocations(Run run) -> std::size_t {
  auto& state = counter();
  state.allocations = 0;
  state.counting = true;
  run();
  state.counting = false;
  return state.allocations;
}

struct Leaf {
  hosq::Field<"number", types::Int64> number;
};

using Child =
    Elem<scan::object | decode::to<Leaf> | store::assign, encode::value>;

struct Document {
  hosq::Entry<hosq::Key<"child">, Child> child;
};

template <class Writer>
auto wire() -> std::string {
  Document doc;
  *doc.child->number = 7;
  std::string bytes;
  check(hosq::dump<Writer>(doc, bytes).is_ok(), "fixture construction");
  return bytes;
}

template <class R>
void checkpoint(std::string_view input) {
  R r;
  typename R::state_type state;
  r.reset(state, input);
  check(next_token(r, state), "root token");
  check(r.current_token(state).type == TokenType::ObjectBegin, "root opening");
  check(next_token(r, state), "root key");
  const auto parent = state.checkpoint();
  check(next_token(r, state), "inner object");
  check(r.current_token(state).type == TokenType::ObjectBegin, "inner opening");
  check(next_token(r, state), "inner key");
  const auto nested = state.checkpoint();
  check(next_token(r, state), "inner value");
  const auto scalar = r.current_token(state);
  check(scalar.type == TokenType::Scalar, "scalar token");
  check(next_token(r, state), "inner close");
  check(next_token(r, state), "outer close");
  state.rollback(nested);
  check(next_token(r, state), "replayed inner value");
  check(r.current_token(state).offset == scalar.offset,
        "nested rollback offset");
  state.rollback(parent);
  check(next_token(r, state), "replayed inner object");
  check(r.current_token(state).type == TokenType::ObjectBegin,
        "parent rollback");
  // Reset while a container is still open, rather than after all frames popped.
  r.reset(state, input);
  check(next_token(r, state), "root after resetting active nested state");
  check(r.current_token(state).type == TokenType::ObjectBegin, "reset root");
}

template <class T>
struct Branch {
  hosq::Field<"child", T> child;
};

// A dynamic reader may keep four frames inline. Reach the fifth frame
// before taking the snapshot so the allocation control exercises growth.
template <class R>
void deep_checkpoint(std::string_view input) {
  R reader;
  typename R::state_type state;
  reader.reset(state, input);
  for (int depth = 0; depth < 5; ++depth) {
    check(next_token(reader, state) &&
              reader.current_token(state).type == TokenType::ObjectBegin,
          "deep object opening");
    check(next_token(reader, state), "deep key");
  }
  const auto saved = state.checkpoint();
  check(next_token(reader, state), "deep value");
  state.rollback(saved);
  check(next_token(reader, state) &&
            reader.current_token(state).type == TokenType::Scalar,
        "deep rollback");
}

template <class R, class Shallow, class Dynamic, class Writer>
void exercise() {
  const auto bytes = wire<Writer>();
  const std::string_view truncated(bytes.data(), bytes.size() - 1);
  Document out, partial, too_deep;
  Error error{};
  check(count_allocations([&]() -> auto {
          error = hosq::detail::parse_value<R>(out, bytes);
        }) == 0,
        "full typed read allocated");
  check(!error && *out.child->number == 7, "typed output mismatch");
  check(count_allocations([&]() -> auto { checkpoint<R>(bytes); }) == 0,
        "checkpoint or rollback allocated");
  check(count_allocations([&]() -> auto {
          error = hosq::detail::parse_value<Shallow>(too_deep, bytes);
        }) == 0,
        "depth error allocated");
  check(error.code == ErrorCode::depth_limit_exceeded && error.path.empty(),
        "expected depth error with no allocating path");
  check(count_allocations([&]() -> auto {
          error = hosq::detail::parse_value<R>(partial, truncated);
        }) == 0,
        "malformed input allocated");
  check(error.has_error() && error.path.empty(),
        "expected malformed-input error");
  Branch<Branch<Branch<Document>>> tree;
  std::string deep;
  check(hosq::dump<Writer>(tree, deep).is_ok(), "deep fixture construction");
  check(count_allocations([&]() -> auto { deep_checkpoint<R>(deep); }) == 0,
        "fixed deep checkpoint allocated");
  check(count_allocations([&]() -> auto { deep_checkpoint<Dynamic>(deep); }) > 0,
        "allocation counter did not see the dynamic frames");
}

void test_static_dom() {
  using Fixed = json::ZeroAllocReader<4>;
  constexpr auto padding = hosq::Document<>::padding_bytes;
  auto padded = []<std::size_t N>(const std::array<char, N>& text) -> auto {
    std::array<char, N - 1 + hosq::Document<>::padding_bytes> buffer{};
    std::copy_n(text.begin(), N - 1, buffer.begin());
    return buffer;
  };
  auto input = padded(std::to_array(
      R"({"ch\u0069ld":["a long string with a newline\nend",1.25]})"));
  auto replacement = padded(std::to_array("[1,2,3,4]"));
  auto full = padded(std::to_array("[1,2,3,4,5]"));
  auto malformed = padded(std::to_array(R"({"key":"\uD800"})"));
  auto deep = padded(std::to_array("[[[[[]]]]]"));
  std::string large = "[0";
  for (int i = 1; i < 512; ++i) large += ",1";
  large += "]";
  large.resize(large.size() + padding);
  check(count_allocations([&]() -> void {
          hosq::Document<StaticDom<5>> doc{};
          doc.borrow(input, input.size() - padding);
          check(!hosq::parse<Fixed>(doc), "static DOM read");
          check(doc.view()["child"][0] == "a long string with a newline\nend",
                "static DOM string");
          check(doc.view()["child"][1] == 1.25, "static DOM number");
          doc.borrow(full, full.size() - padding);
          check(hosq::parse<Fixed>(doc).code == ErrorCode::output_too_large &&
                    !doc,
                "static DOM overflow");
          doc.borrow(replacement, replacement.size() - padding);
          check(!hosq::parse<Fixed>(doc), "static DOM reuse after failure");
          doc.borrow(malformed, malformed.size() - padding);
          check(hosq::parse<Fixed>(doc).has_error() && !doc,
                "static DOM invalid string");
          doc.borrow(deep, deep.size() - padding);
          check(hosq::parse<Fixed>(doc).code == ErrorCode::depth_limit_exceeded,
                "static DOM depth limit");
          hosq::Document<StaticDom<512>> short_by_one;
          short_by_one.borrow(large, large.size() - padding);
          check(hosq::parse<Fixed>(short_by_one).code ==
                    ErrorCode::output_too_large,
                "integer run must not grow");
          hosq::Document<StaticDom<513>> exact;
          exact.borrow(large, large.size() - padding);
          check(!hosq::parse<Fixed>(exact), "integer run exact fit");
        }) == 0,
        "static DOM allocated");
}

void test_json() {
  using Fixed = json::ZeroAllocReader<8>;
  constexpr std::string_view valid = R"({"ch\u0069ld":{"number":7}})";
  constexpr std::string_view malformed = R"({"ch\u0069ld":{"number":)}})";
  Document doc;
  Error error{};
  check(count_allocations([&]() -> auto {
          error = hosq::detail::parse_value<Fixed>(doc, valid);
        }) == 0,
        "JSON escaped key allocated");
  check(!error && *doc.child->number == 7, "JSON escaped key mismatch");
  check(count_allocations([&]() -> auto { checkpoint<Fixed>(valid); }) == 0,
        "JSON checkpoint allocated");

  struct Nested {
    hosq::Field<"number", types::Int64> number;
    hosq::Field<"child", Child> child;
  };

  using Row =
      Elem<scan::object | decode::to<Nested> | store::assign, encode::value>;

  struct Pair {
    Row first;
    Row second;
  };

  for (
      auto [input, expected] :
      {std::pair{
           R"([{"number":0,"child":{"number":0}},{"child":{"number":1},"number":2}])",
           ErrorCode::ok},
       std::pair{R"([{"number":0,"child":{"number":1},"number":2},{}])",
                 ErrorCode::duplicate_member},
       std::pair{R"([{"number":0,"child":{"number":1,"number":2}},{}])",
                 ErrorCode::duplicate_member}}) {
    Pair pair;
    check(count_allocations([&]() -> auto {
            error = hosq::detail::parse_value<Fixed>(pair, input);
          }) == 0,
          "per-object write tracking allocated");
    check(error.code == expected, "nested write tracking result");
    if (!error) check(*pair.second->number == 2, "second object value");
  }
  Document partial;
  check(count_allocations([&]() -> auto {
          error = hosq::detail::parse_value<Fixed>(partial, malformed);
        }) == 0,
        "JSON malformed input allocated");
  check(error.has_error() && error.path.empty(), "JSON malformed input result");
  check(count_allocations([&]() -> auto {
          error = hosq::detail::parse_value<json::ZeroAllocReader<1>>(partial,
                                                                      valid);
        }) == 0,
        "JSON depth error allocated");
  check(error.code == ErrorCode::depth_limit_exceeded, "JSON depth error");
}

void test_special_cbor() {
  constexpr std::array<char, 8> indefinite{
      static_cast<char>(0xbf), static_cast<char>(0x65), 'c', 'h', 'i', 'l', 'd',
      static_cast<char>(0xff)};
  Error error{};
  Document value;
  check(count_allocations([&]() -> auto {
          error = hosq::detail::parse_value<cbor::ZeroAllocReader<4>>(
              value, std::string_view(indefinite.data(), indefinite.size()));
        }) == 0,
        "CBOR indefinite map failure allocated");
  check(error.has_error(), "odd indefinite map must fail");
  cbor::ZeroAllocReader<4> reader;
  decltype(reader)::state_type state;
  constexpr std::string_view max_array = "\x9b\xff\xff\xff\xff\xff\xff\xff\xff";
  reader.reset(state, max_array);
  check(count_allocations([&]() -> auto {
          check(!next_token(reader, state),
                "unrepresentable CBOR count accepted");
        }) == 0,
        "CBOR oversize count allocated");
}

}  // namespace

auto main() -> int {
  try {
    static_assert(sizeof(hosq::msgpack::Reader<>::PackedCountedFrame) == 8);
    static_assert(sizeof(hosq::cbor::Reader<>::PackedCountedFrame) == 8);
    exercise<hosq::msgpack::Reader<8, hosq::FrameStorage::fixed>,
             hosq::msgpack::ZeroAllocReader<1>, hosq::msgpack::Reader<8>,
             hosq::msgpack::Writer<>>();
    exercise<hosq::cbor::ZeroAllocReader<8>, hosq::cbor::ZeroAllocReader<1>,
             hosq::cbor::Reader<8>, hosq::cbor::Writer<>>();
    exercise<hosq::bson::ZeroAllocReader<8>, hosq::bson::ZeroAllocReader<1>,
             hosq::bson::Reader<8>, hosq::bson::Writer<>>();
    exercise<hosq::flexbuffers::ZeroAllocReader<8>,
             hosq::flexbuffers::ZeroAllocReader<1>, hosq::flexbuffers::Reader<8>,
             hosq::flexbuffers::Writer<>>();
    test_special_cbor();
    test_static_dom();
    test_json();
  } catch (const std::exception& failure) {
    std::cerr << failure.what() << '\n';
    return 1;
  }
}
