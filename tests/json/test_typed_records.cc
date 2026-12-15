#include <gtest/gtest.h>

#include <bit>
#include <cstdint>
#include <string>
#include <string_view>

#include "hosq/format/json/reader.hh"
#include "hosq/hosq.hh"

namespace {
namespace hj = hosq::json;
namespace t = hosq::types;
using R = hj::Reader<>;
using Strict = hj::Reader<hj::ParseOption().check_duplication(true).jit(false)>;

struct Record {
  hosq::Field<"id", t::Int64> id;
  hosq::Field<"name", t::String> name;
  hosq::Field<"value", t::Float64> value;
  hosq::Field<"ok", t::Bool> ok;
};

using Item = hosq::Elem<hosq::scan::object | hosq::decode::to<Record> |
                            hosq::store::assign,
                        hosq::encode::value>;

template <class Reader, class T>
auto read(hosq::Document<T>& doc, std::string_view wire) {
  doc.assign(wire);
  return hosq::parse<Reader>(doc);
}

struct Records {
  hosq::Field<"items", t::Array<Item>> items;
};

TEST(JsonTypedRecords, DocumentRetainsCompactRowText) {
  for (int n : {0, 1, 7, 8, 15, 16, 17, 31, 32, 63, 64, 127, 128, 255}) {
    auto text = std::string(n, 's');
    auto row = R"({"id":-7,"name":")" + text + R"(","value":-0.0,"ok":true})";
    std::string input = R"({"items":[)";
    for (int i = 0; i < 12; ++i) input += row + ",";
    input += R"({"id":9,"name":"語\n\uD83D\uDE00","value":1.5,"ok":false}]})";
    hosq::Document<Records> doc;
    ASSERT_FALSE(read<R>(doc, input));
    input.assign(input.size(), '#');
    ASSERT_EQ(doc->items->size(), 13u);
    for (int i = 0; i < 12; ++i) {
      const auto& item = (*doc->items)[i];
      EXPECT_EQ(*item.id, -7);
      EXPECT_EQ(*item.name, text);
      EXPECT_EQ(std::bit_cast<std::uint64_t>(*item.value),
                std::bit_cast<std::uint64_t>(-0.0));
      EXPECT_TRUE(*item.ok);
    }
    EXPECT_EQ(*doc->items->back().name, "語\n😀");
  }
}

TEST(JsonTypedRecords, LateMismatchUsesNormalRules) {
  std::string prefix = R"({"items":[)";
  for (int i = 0; i < 16; ++i)
    prefix += R"({"id":1,"name":"abc","value":0,"ok":true},)";
  hosq::Document<Records> doc;
  ASSERT_FALSE(
      read<R>(doc, prefix + R"({"ok":true,"value":5e-9,"name":"x","id":2}]})"));
  ASSERT_EQ(doc->items->size(), 17u);
  EXPECT_EQ(*doc->items->back().id, 2);
  EXPECT_EQ(*doc->items->back().value, 5e-9);
  for (std::string tail :
       {R"({"id":2,"name":"bad\q","value":1,"ok":true}]})",
        R"({"id":2,"name":"bad\uD800","value":1,"ok":true}]})",
        R"({"id":2,"name":"x","value":1,"ok":true,"id":3}]})",
        R"({"id":2,"name":"x","value":1,"ok":true}]},)",
        R"({"id":2,"name":"x","value":1,"ok":true,})",
        R"({"id":2,"name":"x","value":1.,"ok":true}]})",
        R"({"id":2,"name":"x","value":1,"ok":true})",
        "{\"id\":2,\"name\":\"\xC0\xAF\",\"value\":1,\"ok\":true}]}"}) {
    hosq::Document<Records> invalid;
    EXPECT_TRUE(read<R>(invalid, prefix + tail)) << tail;
  }
  hosq::Document<Records> shallow;
  EXPECT_TRUE(read<hj::Reader<hj::ParseOption().max_depth(2)>>(
      shallow, prefix + R"({"id":2,"name":"x","value":1,"ok":true}]})"));
  hosq::Document<Records> strict;
  auto err = read<Strict>(
      strict,
      prefix + R"({"id":2,"name":"x","value":1,"ok":true,"\u0069d":3}]})");
  EXPECT_EQ(err.code, hosq::ErrorCode::duplicate_member);
}

TEST(JsonTypedRecords, NumericDelimitersAndLongFractions) {
  struct Samples {
    hosq::Field<"samples", t::Array<t::Float64>> samples;
  };

  for (auto literal :
       {"0.1234567890123456789", "-0.000000000000000000000001",
        "123.45678901234567", "-78.50000000000000000e-10",
        "0.00000000000000000123456789", "-0.000000000000000000"}) {
    auto input = std::string(R"({"samples":[)") + literal + ",\n    3,\r\n\t4]}";
    hosq::Document<Samples> actual, reference;
    ASSERT_FALSE(read<R>(actual, input));
    ASSERT_FALSE(read<Strict>(reference, input));
    ASSERT_EQ(actual->samples->size(), 3u);
    ASSERT_EQ(reference->samples->size(), 3u);
    EXPECT_EQ(std::bit_cast<std::uint64_t>(actual->samples->front()),
              std::bit_cast<std::uint64_t>(reference->samples->front()));
  }
  for (auto bad : {"0.123456789012345678901", "0.123456789012345678901x]}",
                   "0.00000000000000e]}", "-01.0000000000000]}", "1,\n    ]}"}) {
    hosq::Document<Samples> doc;
    EXPECT_TRUE(read<R>(doc, std::string(R"({"samples":[)") + bad));
  }
}

TEST(JsonTypedRecords, IntegerRunsValidateEveryTokenAndSeparator) {
  struct Columns {
    hosq::Field<"id", t::Int64> id;
    hosq::Field<"data", t::Array<t::Int32>> data;
  };

  for (int width = 1; width <= 8; ++width) {
    std::string digits(width, '9');
    for (std::string sep : {",", ", ", ",\n    ", ",\r\n\t     "}) {
      std::string head = R"({"id":7,"data":[)";
      for (int n = 0; n < 23; ++n) head += digits + sep;
      auto tail = sep + digits + ",-19,0,2147483647]}";
      hosq::Document<Columns> good;
      ASSERT_FALSE(read<R>(good, head + digits + tail));
      ASSERT_EQ(good->data->size(), 28u);
      EXPECT_EQ(good->data->front(), std::stoi(digits));
      EXPECT_EQ((*good->data)[23], std::stoi(digits));
      EXPECT_EQ((*good->data)[25], -19);
      EXPECT_EQ(good->data->back(), 2147483647);
      for (std::string bad :
           {"00", "1x", "2147483648", "-", "3,\v4", "3 4", "9,"}) {
        hosq::Document<Columns> invalid;
        EXPECT_TRUE(read<R>(invalid, head + bad + tail));
      }
      for (int i = 0; i < width; ++i) {
        auto corrupt = digits;
        corrupt[i] = ':';
        hosq::Document<Columns> invalid;
        EXPECT_TRUE(read<R>(invalid, head + corrupt + tail));
      }
    }
  }
}

TEST(JsonTypedRecords, PermutationsResumeAfterTheOrderedPrefix) {
  const std::string first = R"({"ok":false,"name":"a","value":-0.25,"id":7})";
  const std::string normal = R"({"id":8,"name":"b","value":1.5,"ok":true})";
  const std::string late = R"({"id":9,"name":"c","ok":false,"value":3})";
  for (auto head : {first, normal}) {
    auto prefix = R"({"items":[)" + head + "," + normal + "," + late + ",";
    hosq::Document<Records> doc;
    ASSERT_FALSE(read<R>(doc, prefix + first + "]}"));
    ASSERT_EQ(doc->items->size(), 4u);
    EXPECT_EQ(*doc->items->front().id, head == first ? 7 : 8);
    EXPECT_TRUE(*(*doc->items)[1].ok);
    EXPECT_EQ(*(*doc->items)[2].name, "c");
    EXPECT_EQ(*(*doc->items)[2].value, 3.);
    EXPECT_FALSE(*(*doc->items)[2].ok);
    EXPECT_EQ(*doc->items->back().value, -0.25);
    for (auto tail : {R"({"id":9,"ok":true,"id":8,"value":1})",
                      R"({"id":9,"ok":true,"name":"x","ok":true})",
                      R"({"ok":true,"name":"x","id":7})",
                      R"({"ok" true,"name":"x","id":7,"value":1})",
                      R"({"ok":true,"name":"x","id":7,"value":"bad"})"}) {
      hosq::Document<Records> invalid;
      EXPECT_TRUE(read<R>(invalid, prefix + tail + "]}"));
    }
  }
}

}  // namespace
