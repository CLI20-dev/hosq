#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
#include <string_view>

#include "hosq/bson/reader.hh"
#include "hosq/bson/writer.hh"
#include "hosq/cbor/reader.hh"
#include "hosq/cbor/writer.hh"
#include "hosq/flexbuffers/reader.hh"
#include "hosq/flexbuffers/writer.hh"
#include "hosq/hosq.hh"
#include "hosq/json/reader.hh"
#include "hosq/msgpack/reader.hh"
#include "hosq/msgpack/writer.hh"

namespace {
bool counting = false;
std::size_t allocations = 0;
auto allocate(std::size_t size) -> void* {
  if (counting) ++allocations;
  if (auto* p = std::malloc(size == 0 ? 1 : size)) return p;
  throw std::bad_alloc{};
}
}  // namespace

// Only this standalone executable overrides allocation. Inputs and outputs
// are set up before counting, with no warm-up of the Reader being tested.
auto operator new(std::size_t size) -> void* { return allocate(size); }
auto operator new[](std::size_t size) -> void* { return allocate(size); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {
using namespace hosq;

void check(bool good, const char* label) {
  if (!good) {
    std::fprintf(stderr, "%s (allocations: %zu)\n", label, allocations);
    std::abort();
  }
}

template <class Run>
auto count_allocations(Run run) -> std::size_t {
  allocations = 0;
  counting = true;
  run();
  counting = false;
  return allocations;
}

struct Leaf {
  types::Int64<"number"> number;
};
using Child =
    Elem<scan::object | decode::to<Leaf> | store::assign, encode::value>;
struct Document {
  types::Field<"child", Child> child;
};

template <class Writer>
auto wire() -> std::string {
  Document doc;
  *doc.child->number = 7;
  std::string bytes;
  Writer writer(bytes);
  check(encode_into(doc, writer), "fixture construction");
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

template <class R, class Shallow, class Dynamic, class Writer>
void exercise() {
  const auto bytes = wire<Writer>();
  const std::string_view truncated(bytes.data(), bytes.size() - 1);
  Document out, partial, too_deep;
  Error error{};
  check(count_allocations([&] { error = parse<R>(out, bytes); }) == 0,
        "full typed read allocated");
  check(!error && *out.child->number == 7, "typed output mismatch");
  check(count_allocations([&] { checkpoint<R>(bytes); }) == 0,
        "checkpoint or rollback allocated");
  check(count_allocations([&] { error = parse<Shallow>(too_deep, bytes); }) == 0,
        "depth error allocated");
  check(error.code == ErrorCode::depth_limit_exceeded && error.path.empty(),
        "expected depth error with no allocating path");
  check(count_allocations([&] { error = parse<R>(partial, truncated); }) == 0,
        "malformed input allocated");
  check(bool(error) && error.path.empty(), "expected malformed-input error");
  // Positive control: snapshots on the dynamically backed Reader allocate.
  check(count_allocations([&] { checkpoint<Dynamic>(bytes); }) > 0,
        "allocation counter did not see the dynamic frames");
}

void test_json() {
  using Fixed = json::ZeroAllocReader<8>;
  constexpr std::string_view valid = R"({"ch\u0069ld":{"number":7}})";
  constexpr std::string_view malformed = R"({"ch\u0069ld":{"number":)}})";
  Document doc;
  Error error{};
  check(count_allocations([&] { error = parse<Fixed>(doc, valid); }) == 0,
        "JSON escaped key allocated");
  check(!error && *doc.child->number == 7, "JSON escaped key mismatch");
  check(count_allocations([&] { checkpoint<Fixed>(valid); }) == 0,
        "JSON checkpoint allocated");
  Document partial;
  check(
      count_allocations([&] { error = parse<Fixed>(partial, malformed); }) == 0,
      "JSON malformed input allocated");
  check(bool(error) && error.path.empty(), "JSON malformed input result");
  check(count_allocations([&] {
          error = parse<json::ZeroAllocReader<1>>(partial, valid);
        }) == 0,
        "JSON depth error allocated");
  check(error.code == ErrorCode::depth_limit_exceeded, "JSON depth error");
}

void test_special_cbor() {
  constexpr std::array<char, 8> indefinite{
      char(0xbf), char(0x65), 'c', 'h', 'i', 'l', 'd', char(0xff)};
  Error error{};
  Document value;
  check(count_allocations([&] {
          error = parse<cbor::ZeroAllocReader<4>>(
              value, std::string_view(indefinite.data(), indefinite.size()));
        }) == 0,
        "CBOR indefinite map failure allocated");
  check(bool(error), "odd indefinite map must fail");
  cbor::ZeroAllocReader<4> reader;
  decltype(reader)::state_type state;
  constexpr char max_array[] = "\x9b\xff\xff\xff\xff\xff\xff\xff\xff";
  reader.reset(state, {max_array, sizeof(max_array) - 1});
  check(count_allocations([&] {
          check(!next_token(reader, state),
                "unrepresentable CBOR count accepted");
        }) == 0,
        "CBOR oversize count allocated");
}
}  // namespace

int main() {
  static_assert(sizeof(hosq::detail::PackedCountedFrame) == 8);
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
  test_json();
}
