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
    ASSERT_FALSE(borrow ? parse<Reader>(doc, input.data(), input.size())
                        : parse<Reader>(doc, std::string_view(input)));
    auto copy = doc;
    auto moved = std::move(doc);
    moved.compact();
    input.assign(input.size(), '#');
    EXPECT_EQ(Access::arena(moved.view()).size(), 6u);
    EXPECT_EQ(moved, copy);
    EXPECT_EQ(moved["b"].as<DomKind::String>(), "a\nb");
    EXPECT_EQ(moved["c"].as<DomKind::String>(), "");
    EXPECT_EQ(std::bit_cast<std::uint64_t>(*moved["a"][0].as<double>()),
              1ULL << 63);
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
    ASSERT_FALSE(parse<Reader>(doc, input));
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

}  // namespace
