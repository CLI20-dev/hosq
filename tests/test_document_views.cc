#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

#include "hosq/document.hh"
#include "hosq/format/bson/reader.hh"
#include "hosq/format/bson/writer.hh"
#include "hosq/format/cbor/reader.hh"
#include "hosq/format/cbor/writer.hh"
#include "hosq/format/flexbuffers/reader.hh"
#include "hosq/format/flexbuffers/writer.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/format/json/simple_reader.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/format/msgpack/reader.hh"
#include "hosq/format/msgpack/writer.hh"
#include "hosq/format/toml/reader.hh"
#include "hosq/format/toml/writer.hh"
#include "hosq/format/yaml/reader.hh"
#include "hosq/format/yaml/writer.hh"

namespace {

using namespace hosq;
namespace t = hosq::types;
using R = json::Reader<>;
static_assert(std::same_as<t::String::storage_type, std::string_view>);
static_assert(
    std::same_as<t::Array<t::Float64>::storage_type, std::span<const double>>);
static_assert(
    std::same_as<t::Array<t::Bool>::storage_type, std::span<const bool>>);

struct Payload {
  Field<"name", t::String> name;
  Field<"labels", t::Array<t::String>> labels;
  Field<"ids", t::Array<t::Int64>> ids;
};

template <class Reader, class Writer>
void round_trip() {
  Payload src;
  std::array<std::string_view, 2> labels{"x", "\t雪"};
  std::array<std::int64_t, 3> ids{5, 7, 8};
  *src.labels = labels;
  *src.ids = ids;
  *src.name = "a\nb";
  std::string wire;
  ASSERT_FALSE(dump<Writer>(src, wire));
  Document<Payload> d;
  d.assign(wire);
  auto e = parse<Reader>(d);
  ASSERT_FALSE(e) << e.detail << " " << e.offset;
  auto handle = d.share();
  d = {};
  EXPECT_EQ(*handle->name, "a\nb");
  ASSERT_EQ(handle->labels->size(), 2u);
  EXPECT_EQ((*handle->labels)[1], "\t雪");
  ASSERT_EQ(handle->ids->size(), 3u);
  EXPECT_EQ((*handle->ids)[2], 8);
  std::string out;
  ASSERT_FALSE(dump<Writer>(*handle, out));
  EXPECT_EQ(out, wire);
}

TEST(DocumentViews, Formats) {
  round_trip<R, json::Writer<>>();
  round_trip<json::SimpleReader, json::Writer<>>();
  round_trip<json::Reader<json::enable<json::check_duplication>>,
             json::Writer<>>();
  round_trip<toml::Reader<>, toml::Writer<>>();
  round_trip<yaml::Reader<>, yaml::Writer<>>();
  round_trip<cbor::Reader<>, cbor::Writer<>>();
  round_trip<msgpack::Reader<>, msgpack::Writer<>>();
  round_trip<bson::Reader<>, bson::Writer<>>();
  round_trip<flexbuffers::Reader<>, flexbuffers::Writer<>>();
}

TEST(DocumentViews, NestedAndRetained) {
  Document<t::Array<t::Array<t::String>>> doc;
  doc.assign(R"([["plain","a\u0000b"],[],["\uD83D\uDE00"]])");
  ASSERT_FALSE(parse<R>(doc));
  auto keep = doc.share();
  auto moved = std::move(doc);
  moved.assign(R"([["\uD800"]])");
  EXPECT_TRUE(parse<R>(moved));
  EXPECT_EQ(keep, moved.share());
  moved.assign("[]");
  ASSERT_FALSE(parse<R>(moved));
  EXPECT_TRUE(moved->value().empty());
  EXPECT_EQ(keep->value()[0][1], std::string_view("a\0b", 3));
  EXPECT_EQ(keep->value()[2][0], "😀");
  Document<t::Array<t::Bool>> flags;
  flags.assign("[true,false]");
  ASSERT_FALSE(parse<R>(flags));
  EXPECT_TRUE(flags->value()[0]);
  EXPECT_FALSE(flags->value()[1]);
}

TEST(DocumentViews, RejectMissingOwner) {
  t::String s;
  EXPECT_EQ(parse<R>(s, R"("hello")").code, ErrorCode::invalid_state);
  t::Array<t::Int32> a;
  EXPECT_EQ(parse<R>(a, "[1]").code, ErrorCode::invalid_state);
}

TEST(DocumentViews, NumericPrefixAndMalformedInput) {
  struct Row {
    Field<"x", t::Array<t::Float64>> x;
    Field<"s", t::String> s;
  };

  using Item =
      Elem<scan::object | decode::to<Row> | store::assign, encode::value>;
  Document<t::Array<Item>> doc;
  for (int n : {0, 1, 2, 3, 4, 5, 31, 32, 33, 100}) {
    std::string input = R"([{"s":"雪\n\uD83D\uDE00","x":[)";
    for (int i = 0; i < n; ++i) {
      if (i) input += ',';
      input += std::to_string(i);
    }
    input += "]}]";
    doc.assign(input);
    ASSERT_FALSE(parse<R>(doc)) << n;
    const auto& row = doc->value()[0];
    EXPECT_EQ(*row.s, "雪\n😀");
    ASSERT_EQ(row.x->size(), static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) EXPECT_EQ((*row.x)[i], i);
  }
  auto pinned = doc.share();
  for (std::string s :
       {R"([{"x":[1,],"s":"a"}])", R"([{"s":"\q","x":[]}])",
        R"([{"s":"\uD800","x":[]}])", "[{\"s\":\"\xc0\x80\",\"x\":[]}]",
        R"([{"x":[],"s":"a","s":"b"}])"}) {
    doc.assign(s);
    EXPECT_TRUE(parse<R>(doc));
    EXPECT_EQ(doc.share(), pinned);
  }
}

TEST(DocumentViews, MappingAndPinnedInput) {
  using Map = t::Mapping<t::String, t::String>;
  Document<Map> doc;
  doc.assign(R"({"x":"value","\u0078":"two"})");
  ASSERT_FALSE(parse<R>(doc));
  auto pinned = doc.share();
  ASSERT_EQ(pinned->value().entries().size(), 2u);
  EXPECT_EQ(pinned->value().entries()[1].first, "x");
  doc.assign(R"({"x":"value","\u0078":"two"})");
  using Strict = json::Reader<json::enable<json::check_duplication>>;
  EXPECT_EQ(parse<Strict>(doc).code, ErrorCode::duplicate_member);
  EXPECT_EQ(pinned->value().entries()[0].second, "value");
}

TEST(DocumentViews, OptionalAndVariantRetainViewsAcrossFallback) {
  struct Choices {
    Optional<"labels", t::Array<t::String>> labels;
    Field<"values", t::Variant<t::Array<t::String>, t::Array<t::Int64>>> values;
  };

  Document<Choices> doc;
  doc.assign(R"({"labels":["one","a\nb"],"values":[12,13]})");
  ASSERT_FALSE(parse<R>(doc));
  auto saved = doc.share();
  ASSERT_TRUE(*saved->labels);
  EXPECT_EQ((**saved->labels)[1], "a\nb");
  EXPECT_EQ(std::get<1>(*saved->values)[1], 13);
  doc.assign(R"({"values":["new"]})");
  ASSERT_FALSE(parse<R>(doc));
  EXPECT_FALSE(*doc->labels);
  EXPECT_EQ(std::get<0>(*doc->values)[0], "new");
  EXPECT_EQ((**saved->labels)[1], "a\nb");
}

TEST(DocumentViews, ArraysCanOwnNontrivialElements) {
  Document<t::Array<t::OwnedString>> doc;
  std::string s(512, 'z');
  doc.assign("[\"" + s + R"(","ok"])");
  ASSERT_FALSE(parse<R>(doc));
  auto handle = doc.share();
  doc = {};
  EXPECT_EQ(handle->value()[0], s);
  EXPECT_EQ(handle->value()[1], "ok");
}

TEST(DocumentViews, ExplicitEmptyArrayReplacesDefault) {
  static constexpr std::array<std::int64_t, 1> fallback{9};

  struct Defaults {
    Default<"numbers", t::Array<t::Int64>> numbers{
        std::span<const std::int64_t>(fallback)};
    Field<"ok", t::Bool> ok;
  };

  Document<Defaults> doc;
  doc.assign(R"({"ok":true})");
  ASSERT_FALSE(parse<R>(doc));
  ASSERT_EQ(doc->numbers->size(), 1u);
  doc.assign(R"({"numbers":[],"ok":true})");
  ASSERT_FALSE(parse<R>(doc));
  EXPECT_TRUE(doc->numbers->empty());
}

TEST(DocumentViews, UnorderedKeysAfterPrefix) {
  struct Row {
    Field<"id", t::Int64> id;
    Field<"item", t::String> item;
    Field<"items", t::Array<t::Int64>> items;
  };

  Document<Row> doc;
  for (const char* wire : {R"({"id":4,"items" : [1,2],"item":"tea"})",
                           R"({"items":[1,2],"item":"tea","id":4})",
                           R"({"item":"tea","id":4,"it\u0065ms":[1,2]})"}) {
    doc.assign(wire);
    ASSERT_FALSE(parse<R>(doc)) << wire;
    EXPECT_EQ(*doc->id, 4);
    EXPECT_EQ(*doc->item, "tea");
    ASSERT_EQ(doc->items->size(), 2u);
    EXPECT_EQ(doc->items->back(), 2);
  }
  const auto pinned = doc.share();
  for (const char* wire :
       {R"({"id":4,"items":[],"id":3})", R"({"id":4,"items":[],"itemx":"x"})",
        R"({"id":4,"items":[],"item" "x"})", R"({"id":4,"items":[],"ite)",
        R"({"id":4,"items":[],"item")", R"({"id":4,"items":[],"item":})"}) {
    doc.assign(wire);
    EXPECT_TRUE(parse<R>(doc)) << wire;
    EXPECT_EQ(doc.share(), pinned);
  }
}

TEST(DocumentViews, NestedDecimalPairsAndFallback) {
  struct Geometry {
    Field<"points", t::Array<t::Array<t::Float64>>> points;
    Field<"tag", t::String> tag;
  };

  Document<Geometry> doc;
  doc.assign(
      R"({"points":[[-0.0,0.000001],[-179.123456,89.9],[12.1234567,1e-4],[1.25, 3.0,4.0],[],[2.0]],"tag":"enough bytes after the pairs"})");
  ASSERT_FALSE(parse<R>(doc));
  auto points = *doc->points;
  ASSERT_EQ(points.size(), 6u);
  ASSERT_EQ(points[0].size(), 2u);
  EXPECT_TRUE(std::signbit(points[0][0]));
  EXPECT_EQ(points[0][1], 0.000001);
  EXPECT_EQ(points[1][0], -179.123456);
  EXPECT_EQ(points[1][1], 89.9);
  EXPECT_EQ(points[2][0], 12.1234567);
  EXPECT_EQ(points[2][1], 1e-4);
  ASSERT_EQ(points[3].size(), 3u);
  EXPECT_EQ(points[3][2], 4.);
  EXPECT_TRUE(points[4].empty());
  EXPECT_EQ(points[5].size(), 1u);
  const auto pin = doc.share();
  for (std::string bad :
       {"01.25,3.0", "1.,3.0", "0.0,-", "1.0,2.0,", "1.0,2.0x"}) {
    doc.assign("{\"points\":[[" + bad +
               R"(]],"tag":"enough bytes for two numbers"})");
    EXPECT_TRUE(parse<R>(doc)) << bad;
    EXPECT_EQ(doc.share(), pin);
  }
}

TEST(DocumentViews, ReorderedNumberArraySpill) {
  struct Row {
    Field<"tag", t::String> tag;
    Field<"numbers", t::Array<t::Float64>> numbers;
  };

  using Item =
      Elem<scan::object | decode::to<Row> | store::assign, encode::value>;
  Document<t::Array<Item>> doc;
  for (int n : {1, 31, 32, 33, 64, 65}) {
    std::string body = R"([{"numbers":[12345678.123456789)";
    for (int i = 1; i < n; ++i) body += ", \n-1234567.123456789";
    doc.assign(body + R"(],"tag":"ok"}])");
    ASSERT_FALSE(parse<R>(doc));
    const auto numbers = *doc->value().front().numbers;
    ASSERT_EQ(numbers.size(), static_cast<std::size_t>(n));
    EXPECT_EQ(numbers.front(), 12345678.123456789);
    if (n > 1) EXPECT_EQ(numbers.back(), -1234567.123456789);
    doc.assign(body + R"(,],"tag":"bad"}])");
    EXPECT_TRUE(parse<R>(doc));
  }
}

TEST(DocumentViews, ProjectedSignedIntegerWidths) {
  struct Row {
    Field<"tag", t::String> tag;
    Field<"numbers", t::Array<t::Int64>> numbers;
  };

  using Item =
      Elem<scan::object | decode::to<Row> | store::assign, encode::value>;
  Document<t::Array<Item>> doc;
  for (int width = 7; width <= 18; ++width) {
    const std::string digits(width, '9');
    const std::string head = R"([{"numbers":[)";
    const std::string tail = R"(],"tag":"more than sixteen bytes"}])";
    doc.assign(head + digits + ",-" + digits + tail);
    ASSERT_FALSE(parse<R>(doc));
    auto values = *doc->value().front().numbers;
    ASSERT_EQ(values.size(), 2u);
    EXPECT_EQ(values[0], std::stoll(digits));
    EXPECT_EQ(values[1], -std::stoll(digits));
    for (const auto& invalid :
         {"0" + digits, "-0" + digits, digits + "x", digits + ".5"}) {
      doc.assign(head + invalid + tail);
      EXPECT_TRUE(parse<R>(doc)) << invalid;
    }
  }
}

TEST(DocumentViews, ReorderedSpanBlocksKeepEarlierRowsAlive) {
  struct Row {
    Field<"left", t::Array<t::Int64>> left;
    Field<"right", t::Array<t::Int64>> right;
    Field<"samples", t::Array<t::Float64>> samples;
  };

  using Item =
      Elem<scan::object | decode::to<Row> | store::assign, encode::value>;
  constexpr std::array lengths{0, 1, 7, 31, 32, 33, 65, 2};
  std::string wire = "[";
  for (int i = 0; i < 96; ++i) {
    if (i) wire += ',';
    auto values = [&](int sign) -> std::string {
      std::string s = "[";
      for (int j = 0; j < lengths[i % lengths.size()]; ++j) {
        if (j) s += ',';
        s += std::to_string(sign * (100 * i + j));
      }
      return s + "]";
    };
    const auto a = "\"left\":" + values(1);
    const auto b = "\"right\":" + values(-1);
    const auto c = "\"samples\":[" + std::to_string(i) + ".25]";
    wire += "{" + (i % 2 ? c + "," + b + "," + a : a + "," + b + "," + c) + "}";
  }
  wire += ']';
  Document<t::Array<Item>> doc;
  doc.assign(wire);
  ASSERT_FALSE(parse<R>(doc));
  auto pin = doc.share();
  wire.replace(wire.rfind("95.25"), 5, "95e+");
  doc.assign(wire);
  EXPECT_TRUE(parse<R>(doc));
  EXPECT_EQ(doc.share(), pin);
  doc = {};
  ASSERT_EQ(pin->value().size(), 96u);
  for (int i = 0; i < 96; ++i) {
    const auto& row = pin->value()[i];
    const auto n = static_cast<std::size_t>(lengths[i % lengths.size()]);
    ASSERT_EQ(row.left->size(), n);
    ASSERT_EQ(row.right->size(), n);
    for (std::size_t j = 0; j < n; ++j) {
      const int expected = 100 * i + static_cast<int>(j);
      EXPECT_EQ((*row.left)[j], expected);
      EXPECT_EQ((*row.right)[j], -expected);
    }
    ASSERT_EQ(row.samples->size(), 1u);
    EXPECT_EQ(row.samples->front(), i + 0.25);
  }
}

}  // namespace
