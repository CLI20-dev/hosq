#include <gtest/gtest.h>

#include <bit>
#include <cstdint>
#include <string>
#include <string_view>

#include "hosq/format/json/reader.hh"
#include "hosq/hosq.hh"

namespace {

using namespace hosq;
using Access = detail::DomInternalAccess;
using Reader = json::Reader<>;

TEST(JsonDomCompact, DirectAndBorrowedStorage) {
  for (bool borrow : {false, true}) {
    std::string input =
        R"({"a":[-0.0000000000000000,1.2345678901234567,18446744073709551615],"b":"a\nb","c":""})";
    Dom doc;
    ASSERT_FALSE(
        borrow
            ? hosq::detail::parse_value<Reader>(doc, input.data(), input.size())
            : hosq::detail::parse_value<Reader>(doc, std::string_view(input)));
    auto copy = doc;
    auto moved = std::move(doc);
    moved.compact();
    input.assign(input.size(), '#');
    EXPECT_EQ(Access::arena(moved.view()).size(), 6u);
    EXPECT_EQ(moved, copy);
    EXPECT_EQ(moved["b"].as<DomKind::String>(), "a\nb");
    EXPECT_EQ(moved["c"].as<DomKind::String>(), "");
    const auto negative_zero = moved["a"][0].as<double>();
    ASSERT_TRUE(negative_zero.has_value());
    EXPECT_EQ(std::bit_cast<std::uint64_t>(*negative_zero), 1ULL << 63);
    EXPECT_EQ(moved["a"][1].as<double>(), 1.2345678901234567);
    EXPECT_EQ(moved["a"][2].as<std::uint64_t>(), UINT64_MAX);
    moved.compact();
    EXPECT_EQ(moved, copy);
  }
}

TEST(JsonDomCompact, EditsAndDetachedNodes) {
  Dom doc;
  const std::string_view input =
      R"({"x":[{"k":"gone"}],"y":["keep","drop"],"z":["wipe"]})";
  for (int pass = 0; pass < 2; ++pass) {
    ASSERT_FALSE(hosq::detail::parse_value<Reader>(doc, input));
    if (pass) doc.compact();
    doc["x"] = 42;
    doc.compact();
    EXPECT_EQ(Access::nodes(doc.view()).size(), 10u);
    ASSERT_TRUE(doc["y"].erase(1));
    doc.compact();
    EXPECT_EQ(Access::nodes(doc.view()).size(), 9u);
    doc["z"].clear();
    doc.compact();
    EXPECT_EQ(Access::nodes(doc.view()).size(), 8u);
    doc["x"] = doc["y"].clone();
    doc.compact();
    EXPECT_EQ(Access::nodes(doc.view()).size(), 9u);
    EXPECT_EQ(Access::arena(doc.view()).size(), 11u);
    ASSERT_TRUE(doc.erase("y"));
    doc.compact();
    EXPECT_EQ(Access::nodes(doc.view()).size(), 6u);
    EXPECT_EQ(Access::arena(doc.view()).size(), 6u);
    EXPECT_EQ(doc.view()["x"][0], "keep");
    doc.clear();
    doc.compact();
    EXPECT_EQ(Access::nodes(doc.view()).size(), 1u);
    EXPECT_TRUE(Access::arena(doc.view()).empty());
  }
}

TEST(JsonDomCompact, ResetDiscardsRootAndReusesOwnedStorage) {
  Dom doc{64};
  for (const auto length : {16, 6000}) {
    const std::string text(length, 'x');
    const auto input = R"({"key":")" + text + R"(","array":[1,2]})";
    ASSERT_FALSE(hosq::detail::parse_value<Reader>(doc, input));
    const auto* nodes = Access::nodes(doc.view()).data();
    const auto* bytes = Access::arena(doc.view()).data();
    const auto capacity = doc.node_capacity();
    auto copy = doc;
    doc.clear();
    EXPECT_TRUE(doc.is<DomKind::Object>());
    doc.reset();
    EXPECT_TRUE(doc.empty());
    EXPECT_EQ(doc.node_capacity(), capacity);
    doc.reset();
    ASSERT_FALSE(hosq::detail::parse_value<Reader>(doc, input));
    EXPECT_EQ(doc, copy);
    if constexpr (detail::use_fast_paths) {
      EXPECT_EQ(Access::nodes(doc.view()).data(), nodes);
      EXPECT_EQ(Access::arena(doc.view()).data(), bytes);
    }
    doc.reset();
  }
}

TEST(JsonDomCompact, ResetEndsBorrowAndKeepsGrownNodes) {
  Dom doc{16};
  std::string input = R"({"items":[0)";
  for (int i = 0; i < 80; ++i) input += ",1";
  input += R"(],"k":"a\nb"})";
  ASSERT_FALSE(
      hosq::detail::parse_value<Reader>(doc, input.data(), input.size()));
  const auto* nodes = Access::nodes(doc.view()).data();
  const auto capacity = doc.node_capacity();
  EXPECT_GT(capacity, 16u);
  doc.reset();
  input.assign(input.size(), '#');
  EXPECT_TRUE(Access::storage(doc).wire.external.empty());
  EXPECT_FALSE(Access::storage(doc).wire.restore);
  ASSERT_FALSE(hosq::detail::parse_value<Reader>(doc, R"({"key":"a\tb"})"));
  EXPECT_EQ(doc.view()["key"], "a\tb");
  if constexpr (detail::use_fast_paths)
    EXPECT_EQ(Access::nodes(doc.view()).data(), nodes);
  const auto* owned_nodes = Access::nodes(doc.view()).data();
  doc.reset();
  std::string next = R"(["a\nb",3])";
  ASSERT_FALSE(hosq::detail::parse_value<Reader>(doc, next.data(), next.size()));
  EXPECT_EQ(doc.view()[0], "a\nb");
  EXPECT_EQ(Access::nodes(doc.view()).data(), owned_nodes);
  doc.compact();
  doc.reset();
  ASSERT_FALSE(hosq::detail::parse_value<Reader>(doc, "true"));
  EXPECT_EQ(doc.view(), true);
}

TEST(JsonDomCompact, ResetOptsOutOfPreservingThePreviousValue) {
  using Strict = json::Reader<json::ParseOption().check_duplication(true)>;
  for (bool borrow : {false, true}) {
    Dom doc{64};
    ASSERT_FALSE(hosq::detail::parse_value<Reader>(doc, R"({"old":1})"));
    for (std::string bad : {R"({"a":0,"\u0061":2})", R"({"x":[1,]})"}) {
      auto decode = [&]() -> Error {
        return borrow ? hosq::detail::parse_value<Strict>(doc, bad.data(),
                                                          bad.size())
                      : hosq::detail::parse_value<Strict>(doc,
                                                          std::string_view(bad));
      };
      const auto before = decode();
      ASSERT_TRUE(before);
      EXPECT_EQ(doc.view()["old"], 1);
      const auto capacity = doc.node_capacity();
      doc.reset();
      const auto after = decode();
      ASSERT_TRUE(after);
      EXPECT_EQ(after.code, before.code);
      EXPECT_EQ(after.offset, before.offset);
      EXPECT_EQ(after.detail, before.detail);
      EXPECT_EQ(after.path, before.path);
      EXPECT_TRUE(doc.empty());
      EXPECT_EQ(doc.node_capacity(), capacity);
      ASSERT_FALSE(hosq::detail::parse_value<Reader>(doc, R"({"old":1})"));
    }
  }
}

}  // namespace
