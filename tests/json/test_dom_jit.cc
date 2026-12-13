#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

#include "hosq/dom.hh"
#include "hosq/format/json/detail/dom_key_jit.hh"
#include "hosq/format/json/detail/dom_row_jit.hh"

#if defined(__aarch64__)
#include "hosq/format/json/reader.hh"
#include "hosq/hosq.hh"
#endif

#if defined(HOSQ_JSON_DOM_NATIVE_KEYS)
#include <sys/mman.h>

namespace {

using hosq::DomKind;
using hosq::detail::DomNode;
using hosq::detail::kDomNullIdx;
using hosq::detail::kDomPlainJsonString;
using hosq::json::detail::DomKeyJit;
using hosq::json::detail::DomRowJit;

class JsonDomJit : public ::testing::Test {
 protected:
  void SetUp() override {
    constexpr std::size_t size = 4096;
    void* page = mmap(nullptr, size, PROT_READ | PROT_WRITE,
                      MAP_PRIVATE | MAP_ANON, -1, 0);
    ASSERT_NE(page, MAP_FAILED);
    const int result = mprotect(page, size, PROT_READ | PROT_EXEC);
    const int error = result == 0 ? 0 : errno;
    ASSERT_EQ(munmap(page, size), 0);
    if (result != 0 && (error == EACCES || error == EPERM)) {
      GTEST_SKIP() << "Executable mappings are unavailable";
    }
    ASSERT_EQ(result, 0) << std::strerror(error);
  }
};

TEST_F(JsonDomJit, CachedProgramRequiresExactImageAndExclusiveOwnership) {
  struct Slot {};

  using Page = hosq::json::detail::DomCodePage<Slot>;
  constexpr std::array<std::uint32_t, 2> words{1, 2};
  void* address{};
  {
    Page first;
    ASSERT_TRUE(first.publish(words.data(), sizeof(words)));
    address = first.get();
  }
  {
    Page reused;
    ASSERT_TRUE(reused.publish(words.data(), sizeof(words)));
    EXPECT_EQ(reused.get(), address);
    Page nested;
    ASSERT_TRUE(nested.publish(words.data(), sizeof(words)));
    EXPECT_NE(nested.get(), address);
    EXPECT_EQ(std::memcmp(address, words.data(), sizeof(words)), 0);
  }
  Page changed;
  auto other = words;
  other.back()++;
  ASSERT_TRUE(changed.publish(other.data(), sizeof(other)));
  EXPECT_NE(changed.get(), address);
  EXPECT_EQ(std::memcmp(changed.get(), other.data(), sizeof(other)), 0);
}

TEST_F(JsonDomJit, PositionPredictionReturnsCanonicalKeyId) {
  DomKeyJit jit;
  std::array<char, 17> a{}, b{};
  std::memcpy(a.data(), R"("key":)", 6);
  std::memcpy(b.data(), R"("tag":)", 6);
  for (unsigned i = 0; i < DomKeyJit::training_rows; ++i) {
    jit.observe(a.data(), 6, 0);
    jit.observe(b.data(), 6, 1);
  }
  jit.publish();
  ASSERT_TRUE(jit.ready());
  ASSERT_TRUE(jit.predictable());
  for (auto* key : {a.data(), b.data()}) {
    EXPECT_EQ(jit.predict(key, 0), jit.match(key));
    EXPECT_EQ(jit.predict(key, 1), jit.match(key));
  }
  a[5] = ' ';
  EXPECT_EQ(jit.predict(a.data(), 0), 0u);
}

TEST_F(JsonDomJit, KeyMatcherChecksFullWireSpelling) {
  constexpr std::array<std::string_view, 4> keys{
      R"("a":)", R"("record_label":)", R"("record_level":)", R"("rare":)"};
  DomKeyJit jit;
  for (unsigned row = 0; row < DomKeyJit::training_rows; ++row) {
    for (const auto key : keys) {
      if (key != keys.back() || row == 0)
        jit.observe(key.data(), static_cast<unsigned>(key.size()));
    }
  }
  jit.publish();
  ASSERT_TRUE(jit.ready());

  const auto match = [&](std::string_view key) -> unsigned {
    std::array<char, 16> wire{};
    std::memcpy(wire.data(), key.data(), key.size());
    return jit.match(wire.data());
  };
  for (unsigned i = 0; i + 1 < keys.size(); ++i)
    EXPECT_EQ(match(keys[i]), keys[i].size() | (i << 4));
  for (const auto miss : {keys.back(), std::string_view{R"("record_label" )"},
                          std::string_view{R"("record_labels":)"},
                          std::string_view{R"("record_lever":)"}})
    EXPECT_EQ(match(miss), 0u) << miss;
}

TEST_F(JsonDomJit, SharedPrefixKeepsExactIdsAcrossLookupStrategies) {
  // The last two suffixes share a first digit with key1. With only two
  // candidates the native chain also has to reject a changed prefix.
  for (unsigned count : {2u, 12u}) {
    DomKeyJit jit;
    std::array<std::string, 12> keys;
    for (unsigned i = 0; i < count; ++i) {
      keys[i] = "\"key" + std::to_string(i) + "\":";
      for (unsigned row = 0; row < DomKeyJit::training_rows; ++row)
        jit.observe(keys[i].data(), static_cast<unsigned>(keys[i].size()), i);
    }
    jit.publish();
    ASSERT_TRUE(jit.ready());
    for (unsigned i = 0; i < count; ++i) {
      std::array<char, 17> wire;
      wire.fill('9');
      std::memcpy(wire.data(), keys[i].data(), keys[i].size());
      const auto packed = keys[i].size() | (i << 4);
      EXPECT_EQ(jit.match(wire.data()), packed);
      EXPECT_EQ(jit.predict(wire.data(), 0), packed);
      for (unsigned j = 0; j < keys[i].size(); ++j) {
        const char saved = wire[j];
        wire[j] = '!';
        EXPECT_EQ(jit.match(wire.data()), 0u) << i << " at " << j;
        wire[j] = saved;
      }
    }
  }
}

TEST_F(JsonDomJit, IndistinguishableShortPrefixesFallBackToExactMatches) {
  DomKeyJit jit;
  constexpr std::array<std::string_view, 6> keys{
      R"("abc":)",        R"("abcdefghi0":)", R"("abcdefghi1":)",
      R"("abcdefghi2":)", R"("abcdefghi3":)", R"("abcdefghi4":)"};
  for (const auto key : keys)
    for (unsigned i = 0; i < DomKeyJit::training_rows; ++i)
      jit.observe(key.data(), static_cast<unsigned>(key.size()));
  jit.publish();
  ASSERT_TRUE(jit.ready());
  for (unsigned i = 0; i < keys.size(); ++i) {
    std::array<char, 17> wire{};
    std::memcpy(wire.data(), keys[i].data(), keys[i].size());
    EXPECT_EQ(jit.match(wire.data()), keys[i].size() | (i << 4));
  }
}

struct RowMember {
  std::uint64_t prefix{};
  std::uint64_t suffix{};
  unsigned length{};
  unsigned key_len{};
  DomKind kind{};
};

// Span order follows the trained shape. Position is the member's wire order.
struct FieldSpan {
  char* start{};
  char* stop{};
  unsigned position{};
};

void expect_node(const DomNode& actual, const DomNode& expected) {
  EXPECT_EQ(actual.kind, expected.kind);
  EXPECT_EQ(actual.aux, expected.aux);
  EXPECT_EQ(actual.extra, expected.extra);
  EXPECT_EQ(actual.next_sibling, expected.next_sibling);
  EXPECT_EQ(actual.count, expected.count);
  EXPECT_EQ(actual.index, expected.index);
}

TEST_F(JsonDomJit, RowMatcherEmitsOrderedAndPermutedLeaves) {
  struct Field {
    std::string_view key;
    std::string_view value;
    DomKind kind;
    std::uint8_t hint;
    std::uint64_t bits;
  };

  constexpr std::array fields{
      Field{.key = R"("id":)",
            .value = "7654321",
            .kind = DomKind::Int64,
            .hint = 0,
            .bits = 7654321},
      Field{.key = R"("temperature": )",
            .value = "-12.345678",
            .kind = DomKind::Double,
            .hint = 1,
            .bits = std::bit_cast<std::uint64_t>(-12.345678)},
      Field{.key = R"("display_name":)",
            .value = R"("northbound platform / 東京𐐷")",
            .kind = DomKind::String,
            .hint = kDomPlainJsonString,
            .bits = 0},
      Field{.key = R"("drift":)",
            .value = "-0.0000",
            .kind = DomKind::Double,
            .hint = 0,
            .bits = std::bit_cast<std::uint64_t>(-0.0)},
  };
  constexpr unsigned first_value = 18;
  for (const auto order :
       {std::array{0u, 1u, 2u, 3u}, std::array{2u, 3u, 0u, 1u}}) {
    const bool permuted = order.front() != 0;
    SCOPED_TRACE(permuted);
    std::string wire = "{";
    std::array<RowMember, fields.size()> members{};
    std::array<std::size_t, fields.size()> starts{}, values{}, stops{};
    for (const auto i : order) {
      const auto& field = fields[i];
      starts[i] = wire.size();
      wire += field.key;
      values[i] = wire.size();
      wire += field.value;
      stops[i] = wire.size();
      wire += ',';

      std::array<char, 16> key{};
      std::memcpy(key.data(), field.key.data(), field.key.size());
      auto& member = members[i];
      std::memcpy(&member.prefix, key.data(), 8);
      std::memcpy(&member.suffix, key.data() + 8, 8);
      member.length = static_cast<unsigned>(field.key.size());
      member.key_len = static_cast<unsigned>(field.key.find('"', 1) - 1);
      member.kind = field.kind;
    }
    wire.back() = '}';
    const auto row_end = wire.size();
    wire.append(DomRowJit::safe_tail_bytes, ' ');
    const auto safe = wire.data() + row_end;

    std::array<FieldSpan, fields.size()> spans{};
    for (unsigned pos = 0; pos < order.size(); ++pos) {
      const auto i = order[pos];
      spans[i] = {.start = wire.data() + starts[i],
                  .stop = wire.data() + stops[i],
                  .position = pos};
    }
    DomRowJit jit;
    ASSERT_TRUE(jit.prepare(members.data(), members.size(), kDomPlainJsonString,
                            permuted));
    std::array<DomNode, 2 * fields.size()> nodes{};
    const void* input =
        permuted ? static_cast<const void*>(spans.data()) : wire.data() + 1;
    const auto run = [&](const char* limit) -> char* {
      return jit.run(input, limit, nodes.data(), first_value, wire.data());
    };
    const auto* result = run(safe);
    ASSERT_NE(result, nullptr);
    if (!permuted) EXPECT_EQ(result, safe);
    for (unsigned pos = 0; pos < order.size(); ++pos) {
      const auto i = order[pos];
      const auto& field = fields[i];
      SCOPED_TRACE(field.key);
      const auto next = first_value + 2 * pos;
      const auto node = 2 * static_cast<std::size_t>(pos);
      expect_node(nodes[node],
                  DomNode::leaf(DomKind::String, kDomPlainJsonString, next,
                                members[i].key_len, starts[i] + 1));
      const bool is_string = field.kind == DomKind::String;
      const auto length =
          is_string ? static_cast<unsigned>(field.value.size() - 2) : 0;
      const auto payload = is_string ? values[i] + 1 : field.bits;
      expect_node(
          nodes[node + 1],
          DomNode::leaf(
              field.kind, field.hint,
              !permuted && pos + 1 == order.size() ? kDomNullIdx : next + 1,
              length, payload));
    }

    const auto expect_miss = [&](std::size_t offset, char byte) -> void {
      const char saved = wire[offset];
      wire[offset] = byte;
      EXPECT_EQ(run(safe), nullptr) << offset;
      wire[offset] = saved;
    };
    expect_miss(starts[2] + members[2].key_len, 'x');
    expect_miss(values[0], '0');
    expect_miss(values[2] + 1, '\x01');
    EXPECT_EQ(run(wire.data()), nullptr);
    // Isolated misses must not disable the kernel. Persistent misses
    // leave subsequent rows to the reader until this run ends.
    const auto try_row = [&](const char* limit) {
      return jit.try_row(input, limit, nodes.data(), first_value, wire.data());
    };
    for (int i = 0; i < 16; ++i) {
      EXPECT_EQ(try_row(wire.data()), nullptr);
      ASSERT_NE(try_row(safe), nullptr);
    }
    for (int i = 0; i < 16; ++i) EXPECT_EQ(try_row(wire.data()), nullptr);
    EXPECT_EQ(try_row(safe), nullptr);
    ASSERT_NE(run(safe), nullptr);
    if (permuted) {
      --spans[1].stop;
      EXPECT_EQ(run(safe), nullptr);
    } else {
      expect_miss(row_end - 1, ']');
    }
  }
}

#if defined(__aarch64__)
TEST_F(JsonDomJit, OrderedBatchCommitsOnlyCompleteRows) {
  constexpr std::array<std::string_view, 6> keys{R"("name":)",  R"("copy":)",
                                                 R"("group":)", R"("a":)",
                                                 R"("b":)",     R"("c":)"};
  constexpr unsigned stride = 1 + 2 * keys.size();
  std::array<RowMember, keys.size()> members{};
  for (unsigned i = 0; i < keys.size(); ++i) {
    auto& m = members[i];
    m.kind = i < 3 ? DomKind::String : DomKind::Double;
    m.length = static_cast<unsigned>(keys[i].size());
    m.key_len = m.length - 3;
    std::memcpy(&m.prefix, keys[i].data(), keys[i].size());
  }

  // Two equal fields with varying values, and one repeated across rows.
  std::string wire = "[";
  for (unsigned i = 0; i < DomRowJit::training_rows; ++i) {
    if (i) wire += ',';
    const auto name = std::to_string(i);
    wire += R"({"name":")" + name + R"(","copy":")" + name +
            R"(","group":"east","a":1.0,"b":2.0,"c":3.0})";
  }
  hosq::Dom training;
  using Plain = hosq::json::Reader<hosq::json::disable<hosq::json::jit>>;
  ASSERT_FALSE(hosq::parse<Plain>(training, std::string_view(wire + "]")));
  const auto nodes = hosq::detail::DomInternalAccess::nodes(training.view());
  ASSERT_EQ(nodes.size(), 1 + stride * DomRowJit::training_rows);
  DomRowJit jit;
  ASSERT_TRUE(jit.prepare_ordered(members.data(), members.size(),
                                  kDomPlainJsonString,
                                  nodes.data() + nodes.size() - stride,
                                  wire.data(), wire.data() + wire.size()));

  const auto begin = wire.size() + 2;
  wire +=
      R"(,{"name":"猫","copy":"猫","group":"west","a":-0.0,"b":0.02,"c":-1.003})";
  const auto first = wire.size();
  wire +=
      R"(,{"name":"12345678901234","copy":"123456789012345","group":"west","a":-2.3,"b":0.04,"c":0.005})";
  const auto second = wire.size();
  wire +=
      R"(,{"name":"end","copy":"end","group":"west","a":null,"b":1.0,"c":2.0}])";
  wire.append(DomRowJit::safe_tail_bytes, ' ');

  std::array<DomNode, 3 * stride> out{};
  auto run = [&](unsigned limit) {
    return jit.try_batch(wire.data() + begin,
                         wire.data() + wire.size() - DomRowJit::safe_tail_bytes,
                         out.data() + 1, 2, wire.data(), limit);
  };
  EXPECT_EQ(run(0).next, nullptr);
  EXPECT_EQ(run(1).next, wire.data() + first);
  EXPECT_EQ(out[stride].kind, DomKind::Null);
  const auto result = run(3);
  ASSERT_EQ(result.next, wire.data() + second);
  EXPECT_EQ(result.remaining, 1u);
  EXPECT_EQ(out[2 * stride].kind, DomKind::Null);
  for (unsigned root : {0u, stride}) {
    EXPECT_EQ(out[root].kind, DomKind::Object);
    EXPECT_EQ(out[root].count, keys.size());
    EXPECT_EQ(out[root].index, root + 1);
    EXPECT_EQ(out[root].next_sibling, root + stride);
    EXPECT_EQ(out[root].tail_distance(), stride - 2);
    EXPECT_EQ(out[root + stride - 1].next_sibling, kDomNullIdx);
  }
  auto spelling = [&](unsigned i) {
    return std::string_view(wire).substr(out[i].offset(), out[i].count);
  };
  EXPECT_EQ(spelling(4), "猫");
  EXPECT_EQ(spelling(stride + 4), "123456789012345");
  EXPECT_EQ(spelling(stride + 6), "west");
  EXPECT_NE(out[6].offset(), out[stride + 6].offset());
  EXPECT_EQ(out[8].bits(), std::bit_cast<std::uint64_t>(-0.0));
  EXPECT_EQ(out[10].bits(), std::bit_cast<std::uint64_t>(0.02));
  EXPECT_EQ(out[12].bits(), std::bit_cast<std::uint64_t>(-1.003));
}
#endif

}  // namespace
#endif
