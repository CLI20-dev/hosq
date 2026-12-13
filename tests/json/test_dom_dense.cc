#include <gtest/gtest.h>

#include <string>
#include <string_view>

#include "hosq/format/json/reader.hh"
#include "hosq/hosq.hh"

namespace {

std::string wide_prefix() {
  std::string row = "{";
  for (int i = 0; i < 40; ++i) {
    if (i) row += ',';
    row += "\"field" + std::to_string(i) + "\":false";
  }
  std::string prefix = "[";
  for (int i = 0; i < 160; ++i) prefix += row + "},";
  return prefix;
}

TEST(JsonDomDense, OwnershipAndStopsAcrossBlocks) {
  using namespace hosq;
  auto prefix = wide_prefix() + "{\"text\":\"";
  ASSERT_GT(prefix.size(), 65536u);
  for (int i = 0; i < 64; ++i) {
    const auto start = prefix + std::string(i, ' ');
    auto wire = start + "𐀀\\n\\\"中\\uD800\\uDC00\"}]";
    Dom<JIT_DISABLE> doc;
    ASSERT_FALSE(parse<json::Reader<>>(doc, std::string_view(wire))) << i;
    wire.assign(wire.size(), '#');
    EXPECT_EQ(doc[160]["text"].as<DomKind::String>(),
              std::string(i, ' ') + "𐀀\n\"中𐀀");
    // Exercise invalid sequences straddling the last vector and block.
    if ((start.size() - 1) % 16 != 15) continue;
    for (auto invalid : {"\xf0\x90\x80", "\xed\xa0\x80", "\x01", "\\uDC00",
                         "\\q", "\xc0\x80", "\xe2"}) {
      auto bad = start + invalid + std::string(80, 'a') + "\"}]";
      Dom<JIT_DISABLE> other;
      EXPECT_TRUE(parse<json::Reader<>>(other, std::string_view(bad))) << i;
    }
  }
}

TEST(JsonDomDense, CollisionScopeGrowthAndDecodedEquality) {
  using namespace hosq;
  const auto key = [](int i) {
    return "abcdefgh" + std::to_string(1000 + i) + std::string(32, 'z');
  };
  const auto prefix = wide_prefix();
  std::string fields;
  for (int i = 0; i < 514; ++i) {
    if (i) fields += ',';
    fields += "\"" + key(i) + "\":" + std::to_string(i);
    if (i != 254 && i != 255 && i != 256 && i != 512) continue;
    auto head = prefix + "{" + fields + ",\"nested\":{" + fields + "}";
    auto valid = head + "}]";
    Dom<JIT_DISABLE> doc;
    ASSERT_FALSE(parse<json::Reader<>>(doc, std::string_view(valid)));
    EXPECT_EQ(doc[160]["nested"][key(i)].as<DomKind::Int64>(), i);
    for (auto duplicate : {key(0), "\\u0061" + key(i).substr(1)}) {
      auto bad = head + ",\"" + duplicate + "\":0}]";
      Dom<JIT_DISABLE> other;
      EXPECT_EQ(parse<json::Reader<>>(other, std::string_view(bad)).code,
                ErrorCode::duplicate_member);
    }
  }
}

TEST(JsonDomDense, IndentationOnDescentAndBetweenArrayValues) {
  using namespace hosq;
  auto prefix = wide_prefix();
  prefix.insert(1, "\n  ");
  for (int width : {0, 1, 2, 3, 4, 5, 7, 8, 15, 16, 31, 32}) {
    const auto gap = "\n" + std::string(width, ' ');
    auto head = prefix + gap + "{" + gap + "\"a\": [" + gap + "0," + gap;
    auto input = head + "\t\r\n 1" + gap + "]" + gap + "}" + gap + "]";
    Dom<JIT_DISABLE> doc;
    ASSERT_FALSE(parse<json::Reader<>>(doc, std::string_view(input))) << width;
    EXPECT_EQ(doc[160]["a"][1].as<DomKind::Int64>(), 1);
    auto invalid = head + "\v1]}]";
    Dom<JIT_DISABLE> other;
    EXPECT_TRUE(parse<json::Reader<>>(other, std::string_view(invalid))) << width;
  }
}

}  // namespace
