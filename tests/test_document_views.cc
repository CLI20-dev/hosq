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
  auto handle = std::move(d);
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

TEST(DocumentViews, BinarySpansAndPlainTextUseDocumentStorage) {
  auto check = []<class Reader, class Writer>() -> void {
    Payload src;
    const std::string text(768, 'q');
    const std::array<std::string_view, 2> labels = {"one", "two"};
    const std::array<std::int64_t, 3> ids = {1, -2, 3};
    *src.name = text;
    *src.labels = labels;
    *src.ids = ids;
    std::string wire;
    ASSERT_FALSE(dump<Writer>(src, wire));
    auto offset = wire.find(text);
    ASSERT_NE(offset, std::string::npos);
    {
      // The direct decoder must reuse the bound wire for plain strings.
      detail::DocumentStorage storage;
      storage.bind(wire);
      Payload payload;
      ASSERT_FALSE(
          detail::Decoder<Reader>(storage).decode_document(payload, wire));
      EXPECT_EQ(payload.name->data(), wire.data() + offset);
      ASSERT_EQ(payload.labels->size(), 2u);
      ASSERT_NE(wire.find("two"), std::string::npos);
      EXPECT_EQ((*payload.labels)[1].data(), wire.data() + wire.find("two"));
    }
    Document<Payload> doc;
    doc.assign(wire);
    ASSERT_FALSE(parse<Reader>(doc));
    ASSERT_EQ(doc->ids->size(), 3u);
    auto moved = std::move(doc);
    EXPECT_EQ((*moved->ids)[1], -2);
    EXPECT_EQ(*moved->name, text);
    moved.reset();
    moved.assign(wire);
    ASSERT_FALSE(parse<Reader>(moved));
    wire.assign(wire.size(), '#');
    EXPECT_EQ(*moved->name, text);
    EXPECT_EQ((*moved->labels)[0], "one");
    EXPECT_EQ((*moved->ids)[2], 3);
  };
  check.template operator()<msgpack::Reader<>, msgpack::Writer<>>();
  check.template operator()<cbor::Reader<>, cbor::Writer<>>();
}

TEST(DocumentViews, BinaryArrayLengthsAndTruncation) {
  auto check = []<class Reader, class Writer>() -> void {
    std::array<std::int64_t, 257> numbers{};
    for (std::size_t i = 0; i < numbers.size(); ++i)
      numbers[i] = static_cast<std::int64_t>(i);
    Document<Payload> doc;
    for (std::size_t n : {0, 1, 15, 16, 64, 257}) {
      Payload src;
      *src.name = "plain";
      *src.labels = {};
      *src.ids = std::span(numbers).first(n);
      std::string wire;
      ASSERT_FALSE(dump<Writer>(src, wire));
      doc.assign(wire);
      ASSERT_FALSE(parse<Reader>(doc));
      ASSERT_EQ(doc->ids->size(), n);
      if (n) EXPECT_EQ(doc->ids->back(), static_cast<std::int64_t>(n - 1));
      wire.pop_back();
      doc.assign(wire);
      EXPECT_TRUE(parse<Reader>(doc));
      EXPECT_FALSE(doc);
    }
  };
  check.template operator()<msgpack::Reader<>, msgpack::Writer<>>();
  check.template operator()<cbor::Reader<>, cbor::Writer<>>();
}

TEST(DocumentViews, TomlReorderedPlainAndEscapedFields) {
  Document<Payload> doc;
  doc.assign(R"(ids = [1, 2]
labels = ["first", "a\tb", "雪"]
name = "x\ny"
)");
  ASSERT_FALSE(parse<toml::Reader<>>(doc));
  EXPECT_EQ(*doc->name, "x\ny");
  ASSERT_EQ(doc->labels->size(), 3u);
  EXPECT_EQ((*doc->labels)[1], "a\tb");
  EXPECT_EQ((*doc->labels)[2], "雪");
  doc.assign("name = \"bad\xff\"\nlabels=[]\nids=[]\n");
  EXPECT_TRUE(parse<toml::Reader<>>(doc));
  EXPECT_FALSE(doc);
}

TEST(DocumentViews, Formats) {
  round_trip<R, json::Writer<>>();
  round_trip<json::SimpleReader, json::Writer<>>();
  round_trip<json::Reader<json::ParseOption().check_duplication(true)>,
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
  auto keep = std::move(doc);
  decltype(doc) moved;
  moved.assign(R"([["\uD800"]])");
  EXPECT_TRUE(parse<R>(moved));
  EXPECT_FALSE(moved);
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
  EXPECT_EQ(hosq::detail::parse_value<R>(s, R"("hello")").code,
            ErrorCode::invalid_state);
  t::Array<t::Int32> a;
  EXPECT_EQ(hosq::detail::parse_value<R>(a, "[1]").code,
            ErrorCode::invalid_state);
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
  for (std::string s :
       {R"([{"x":[1,],"s":"a"}])", R"([{"s":"\q","x":[]}])",
        R"([{"s":"\uD800","x":[]}])", "[{\"s\":\"\xc0\x80\",\"x\":[]}]",
        R"([{"x":[],"s":"a","s":"b"}])"}) {
    doc.assign(s);
    EXPECT_TRUE(parse<R>(doc));
    EXPECT_FALSE(doc);
  }
}

struct ViewOutput {
  Field<"messages", t::Mapping<t::String, t::String>> messages;
  Field<"samples", t::Array<t::Float64>> samples;
};

struct ChildView {
  Field<"title", t::String> title;
  Field<"counter", t::Uint64> counter;
};

struct NestedView {
  Field<"flag", t::Bool> flag;
  Field<"child", Elem<scan::object | decode::to<ChildView> | store::assign,
                      encode::value>>
      child;
  Field<"names", t::Array<t::String>> names;
};

template <class Reader, class Strict, class Trusted, class Shallow>
void check_nested_writer() {
  NestedView input;
  *input.flag = true;
  *input.child.title = "snow 雪";
  *input.child.counter = 4'294'967'296ULL;
  std::array<std::string_view, 12> names{};
  for (std::size_t size : {0, 7, 16, 24, 31, 32, 127, 974, 1024, 4040, 4096}) {
    std::string storage(size, 'k');
    storage += "\n\"雪!";
    names.back() = std::string_view(storage).substr(0, storage.size() - 1);
    for (std::size_t count : {0, 12}) {
      *input.names = std::span<const std::string_view>(names).first(count);
      std::string checked, trusted;
      ASSERT_FALSE(dump<Strict>(input, checked));
      ASSERT_FALSE(dump<Trusted>(input, trusted));
      EXPECT_EQ(checked, trusted);
      Document<NestedView> doc;
      doc.assign(checked);
      ASSERT_FALSE(parse<Reader>(doc));
      EXPECT_EQ(*doc->child.counter, *input.child.counter);
      EXPECT_EQ(*doc->child.title, *input.child.title);
      ASSERT_EQ(doc->names->size(), count);
      if (count) EXPECT_EQ(doc->names->back(), names.back());
    }
  }
  names.back() = "\xED\xA0\x80";
  std::string out;
  auto err = dump<Strict>(input, out);
  EXPECT_EQ(err.code, ErrorCode::invalid_utf8);
  EXPECT_EQ(err.path,
            (ErrorPath{PathSegment::field("names"), PathSegment::element(11)}));
  names.back() = "";
  EXPECT_EQ(dump<Shallow>(input, out).code, ErrorCode::depth_limit_exceeded);
}

TEST(DocumentViews, StagedWritersPreserveNestedFieldsAndReplayFailures) {
  check_nested_writer<yaml::Reader<>, yaml::Writer<>,
                      yaml::Writer<yaml::WriterOptions{.check_utf8 = false}>,
                      yaml::Writer<1>>();
  check_nested_writer<bson::Reader<>, bson::Writer<>,
                      bson::Writer<bson::WriterOptions{.check_utf8 = false}>,
                      bson::Writer<1>>();
  NestedView input;
  *input.child.counter = UINT64_MAX;
  std::string out;
  const auto e = dump<bson::Writer<>>(input, out);
  EXPECT_EQ(e.code, ErrorCode::out_of_range);
  EXPECT_EQ(e.path, (ErrorPath{PathSegment::field("child"),
                               PathSegment::field("counter")}));
}

TEST(DocumentViews, TrustedEscapingPreservesMixedRuns) {
  struct Text {
    Field<"text", t::String> text;
  } input;

  for (int n : {31, 32, 33, 63, 64, 65, 511, 512, 513, 4096}) {
    std::string text(n, 'z');
    for (int i = 0; i < n; i += 11) text[i] = static_cast<char>(i % 32);
    text += "雪\\\"\n";
    *input.text = text;
    std::string checked, trusted;
    ASSERT_FALSE(dump<json::Writer<>>(input, checked));
    ASSERT_FALSE(dump<json::Writer<json::WriterOptions{.check_utf8 = false}>>(
        input, trusted));
    EXPECT_EQ(checked, trusted);
    ASSERT_FALSE(dump<toml::Writer<>>(input, checked));
    ASSERT_FALSE(dump<toml::Writer<toml::WriterOptions{.check_utf8 = false}>>(
        input, trusted));
    EXPECT_EQ(checked, trusted);
  }
}

struct WriterRow {
  Field<"label", t::String> label;
  Field<"points", t::Array<t::Int64>> points;
};

struct WriterRows {
  Field<"rows",
        t::Array<Elem<scan::object | decode::to<WriterRow> | store::assign,
                      encode::value>>>
      rows;
};

template <class Reader, class Strict, class Trusted>
void check_row_views() {
  const std::array<std::int64_t, 3> numbers{-1, 0, 1234567890123};
  std::array<WriterRow, 33> rows{};
  std::string backing(4096, 'x');
  backing += "雪!";
  *rows[0].label = std::string_view(backing).substr(1, backing.size() - 2);
  *rows[3].points = numbers;
  *rows[8].label = "abc";
  WriterRows model;
  *model.rows = rows;
  for (unsigned n : {0, 15, 16, 31, 32, 63, 64, 65, 111, 112, 255, 256, 4095}) {
    std::string text(n, 'a');
    for (int i = 0; i < 32; ++i) text.push_back(static_cast<char>(i));
    text += "\\\"\x7f雪";
    text.append(96, '\\');
    *rows[32].label = text;
    std::string expected, actual;
    ASSERT_FALSE(dump<Strict>(model, expected));
    ASSERT_FALSE(dump<Trusted>(model, actual));
    ASSERT_EQ(expected, actual);
    Document<WriterRows> decoded;
    decoded.assign(actual);
    ASSERT_FALSE(parse<Reader>(decoded));
    ASSERT_EQ(decoded->rows->size(), rows.size());
    EXPECT_EQ(*decoded->rows->front().label, *rows.front().label);
    EXPECT_EQ(*decoded->rows->back().label, text);
    EXPECT_EQ((*decoded->rows)[3].points->back(), numbers.back());
  }
  *rows[32].label = "\xED\xA0\x80";
  std::string out;
  const auto error = dump<Strict>(model, out);
  EXPECT_EQ(error.code, ErrorCode::invalid_utf8);
  EXPECT_EQ(error.path,
            (ErrorPath{PathSegment::field("rows"), PathSegment::element(32),
                       PathSegment::field("label")}));
}

TEST(DocumentViews, WriterBatchesPreserveRecordViewsAndFailurePath) {
  check_row_views<yaml::Reader<>, yaml::Writer<>,
                  yaml::Writer<yaml::WriterOptions{.check_utf8 = false}>>();
  check_row_views<bson::Reader<>, bson::Writer<>,
                  bson::Writer<bson::WriterOptions{.check_utf8 = false}>>();
  check_row_views<json::Reader<>, json::Writer<>,
                  json::Writer<json::WriterOptions{.check_utf8 = false}>>();
}

TEST(DocumentViews, TrustedJsonEscapesEachByteOfShortViews) {
  struct Model {
    Field<"text", t::String> text;
  } input;

  using Trusted = json::Writer<json::WriterOptions{.check_utf8 = false}>;
  for (std::size_t size = 1; size <= 65; ++size) {
    std::string backing(size + 2, 'x');
    *input.text = std::string_view(backing).substr(1, size);
    for (std::size_t i = 1; i <= size; ++i) {
      for (char c : {'x', '"', '\\', '\n', '\0', '\x7f'}) {
        backing[i] = c;
        std::string checked, trusted;
        ASSERT_FALSE(dump<json::Writer<>>(input, checked));
        ASSERT_FALSE(dump<Trusted>(input, trusted));
        ASSERT_EQ(checked, trusted) << size << " / " << i;
      }
      backing[i] = 'x';
    }
  }
}

TEST(DocumentViews, MappingWritesOnlyTheSelectedSlice) {
  std::string key = "label!";
  std::string value = "東京!";
  ViewOutput input;
  input.messages->emplace_back(std::string_view(key).substr(0, 5),
                               std::string_view(value).substr(0, 6));
  input.messages->emplace_back("empty", std::string_view{});
  auto check = [&]<class Reader, class W>() -> void {
    std::string out;
    ASSERT_FALSE(dump<W>(input, out));
    Document<ViewOutput> decoded;
    decoded.assign(out);
    ASSERT_FALSE(parse<Reader>(decoded));
    const auto& pairs = decoded->messages->entries();
    ASSERT_EQ(pairs.size(), 2u);
    EXPECT_EQ(pairs.front().first, "label");
    EXPECT_EQ(pairs.front().second, "東京");
    EXPECT_TRUE(pairs.back().second.empty());
  };
  check.template operator()<yaml::Reader<>, yaml::Writer<>>();
  check.template operator()<bson::Reader<>, bson::Writer<>>();
}

template <class Reader, class Writer>
void check_view_output() {
  ViewOutput input;
  const std::array samples{1.25, -3.75};
  *input.samples = samples;
  input.messages->emplace_back("long-key", std::string_view{});
  input.messages->emplace_back("snow", "雨\n\"");
  std::string wire;
  ASSERT_FALSE(dump<Writer>(input, wire));
  Document<ViewOutput> copy;
  copy.assign(wire);
  ASSERT_FALSE(parse<Reader>(copy));
  const auto& entries = copy->messages->entries();
  ASSERT_EQ(entries.size(), 2u);
  EXPECT_TRUE(entries[0].second.empty());
  EXPECT_EQ(entries[1].second, "雨\n\"");
  ASSERT_EQ(copy->samples->size(), 2u);
  EXPECT_EQ((*copy->samples)[1], -3.75);
  input.messages->emplace_back("another-key", "\xED\xA0\x80");
  EXPECT_TRUE(dump<Writer>(input, wire));
}

template <class Strict, class Trusted>
void check_writer_text_policy() {
  static_assert(Strict::options.check_utf8 && !Trusted::options.check_utf8);
  static_assert(Trusted::options.max_depth == 16);
  for (int n : {0, 64, 4096}) {
    std::string text(n, 'a');
    text += "雪\n\\\"";
    ViewOutput input;
    input.messages->emplace_back("名前", text);
    std::string a, b;
    ASSERT_FALSE(dump<Strict>(input, a));
    ASSERT_FALSE(dump<Trusted>(input, b));
    EXPECT_EQ(a, b);
    // Contract probe only. Never pass malformed text in trusted mode.
    text[n] = static_cast<char>(0xff);
    EXPECT_TRUE(dump<Strict>(input, a));
    EXPECT_FALSE(dump<Trusted>(input, b));
    EXPECT_NE(b.find(static_cast<char>(0xff)), std::string::npos);
    ViewOutput key;
    key.messages->emplace_back(std::string_view(text.data(), n + 1), "ok");
    EXPECT_TRUE(dump<Strict>(key, a));
    EXPECT_FALSE(dump<Trusted>(key, b));
  }
  // Exercise bulk string emission, including expansion next to SIMD boundaries.
  for (int n : {7, 15, 16, 31, 32, 63, 64, 4095, 4096}) {
    std::string text(n, 'x');
    text += "雪\n\"\\\t";
    text += static_cast<char>(0x7f);
    const std::array<std::string_view, 3> labels{"", text, "é"};
    Payload model;
    *model.labels = labels;
    *model.name = text;
    std::string normal, trusted;
    ASSERT_FALSE(dump<Strict>(model, normal));
    ASSERT_FALSE(dump<Trusted>(model, trusted));
    EXPECT_EQ(normal, trusted);
    text[n] = static_cast<char>(0xff);
    EXPECT_TRUE(dump<Strict>(model, normal));
    EXPECT_FALSE(dump<Trusted>(model, trusted));
  }
}

TEST(DocumentViews, WriterTextPolicyIsStaticAndOnlyAffectsValidation) {
  check_writer_text_policy<
      json::Writer<>,
      json::Writer<json::WriterOptions{.max_depth = 16, .check_utf8 = false}>>();
  check_writer_text_policy<
      toml::Writer<>,
      toml::Writer<toml::WriterOptions{.max_depth = 16, .check_utf8 = false}>>();
  check_writer_text_policy<
      yaml::Writer<>,
      yaml::Writer<yaml::WriterOptions{.max_depth = 16, .check_utf8 = false}>>();
  check_writer_text_policy<msgpack::Writer<>,
                           msgpack::Writer<msgpack::WriterOptions{
                               .max_depth = 16, .check_utf8 = false}>>();
  check_writer_text_policy<
      cbor::Writer<>,
      cbor::Writer<cbor::WriterOptions{.max_depth = 16, .check_utf8 = false}>>();
  check_writer_text_policy<
      bson::Writer<>,
      bson::Writer<bson::WriterOptions{.max_depth = 16, .check_utf8 = false}>>();
  check_writer_text_policy<flexbuffers::Writer<>,
                           flexbuffers::Writer<flexbuffers::WriterOptions{
                               .max_depth = 16, .check_utf8 = false}>>();

  ViewOutput key;
  key.messages->emplace_back(std::string_view("a\0b", 3), "ok");
  std::string out;
  EXPECT_TRUE(
      dump<bson::Writer<bson::WriterOptions{.check_utf8 = false}>>(key, out));
  EXPECT_TRUE(
      dump<flexbuffers::Writer<flexbuffers::WriterOptions{.check_utf8 = false}>>(
          key, out));
  using Limited =
      msgpack::Writer<msgpack::WriterOptions{.check_utf8 = false}, 2>;
  EXPECT_TRUE(dump<Limited>(key, out));
}

TEST(DocumentViews, WritersPreserveViewMappingsAndValidateContents) {
  check_view_output<R, json::Writer<>>();
  check_view_output<msgpack::Reader<>, msgpack::Writer<>>();
  check_view_output<cbor::Reader<>, cbor::Writer<>>();
  check_view_output<toml::Reader<>, toml::Writer<>>();
}

template <class Writer>
void check_limited_span() {
  struct Values {
    Field<"n", t::Array<t::Int64>> n;
  };

  const std::array<std::int64_t, 32> items =
      []() -> std::array<std::int64_t, 32> {
    std::array<std::int64_t, 32> a{};
    a.fill(INT64_MAX);
    return a;
  }();
  Values input;
  *input.n = items;
  std::string out;
  const auto e = dump<Writer>(input, out);
  ASSERT_EQ(e.code, ErrorCode::output_too_large);
  ASSERT_EQ(e.path.size(), 2u);
  EXPECT_EQ(e.path[0].name, "n");
  EXPECT_EQ(e.path[1].index, 4u);
}

TEST(DocumentViews, LimitedArrayWritesKeepFailingElementIndex) {
  check_limited_span<bson::Writer<2, 64>>();
  check_limited_span<msgpack::Writer<2, 48>>();
  check_limited_span<cbor::Writer<2, 48>>();
}

TEST(DocumentViews, MappingAndPinnedInput) {
  using Map = t::Mapping<t::String, t::String>;
  Document<Map> doc;
  doc.assign(R"({"x":"value","\u0078":"two"})");
  ASSERT_FALSE(parse<R>(doc));
  auto pinned = std::move(doc);
  doc = {};
  ASSERT_EQ(pinned->value().entries().size(), 2u);
  EXPECT_EQ(pinned->value().entries()[1].first, "x");
  doc.assign(R"({"x":"value","\u0078":"two"})");
  using Strict = json::Reader<json::ParseOption().check_duplication(true)>;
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
  auto saved = std::move(doc);
  doc = {};
  const auto& labels = *saved->labels;
  if (!labels) FAIL() << "missing labels";
  EXPECT_EQ((*labels)[1], "a\nb");
  EXPECT_EQ(std::get<1>(*saved->values)[1], 13);
  doc.assign(R"({"values":["new"]})");
  ASSERT_FALSE(parse<R>(doc));
  EXPECT_FALSE(*doc->labels);
  EXPECT_EQ(std::get<0>(*doc->values)[0], "new");
  EXPECT_EQ((*labels)[1], "a\nb");
}

TEST(DocumentViews, ArrayViewsSurviveDocumentMove) {
  Document<t::Array<t::String>> doc;
  std::string s(512, 'z');
  doc.assign("[\"" + s + R"(","ok"])");
  ASSERT_FALSE(parse<R>(doc));
  auto handle = std::move(doc);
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
  for (const char* wire :
       {R"({"id":4,"items":[],"id":3})", R"({"id":4,"items":[],"itemx":"x"})",
        R"({"id":4,"items":[],"item" "x"})", R"({"id":4,"items":[],"ite)",
        R"({"id":4,"items":[],"item")", R"({"id":4,"items":[],"item":})"}) {
    doc.assign(wire);
    EXPECT_TRUE(parse<R>(doc)) << wire;
    EXPECT_FALSE(doc);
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
  for (std::string bad :
       {"01.25,3.0", "1.,3.0", "0.0,-", "1.0,2.0,", "1.0,2.0x"}) {
    doc.assign("{\"points\":[[" + bad +
               R"(]],"tag":"enough bytes for two numbers"})");
    EXPECT_TRUE(parse<R>(doc)) << bad;
    EXPECT_FALSE(doc);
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
  auto pin = std::move(doc);
  doc = {};
  wire.replace(wire.rfind("95.25"), 5, "95e+");
  doc.assign(wire);
  EXPECT_TRUE(parse<R>(doc));
  EXPECT_FALSE(doc);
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

TEST(DocumentViews, TomlInlineRowsKeepScalarTypes) {
  struct Row {
    Field<"a", t::Float64> a;
    Field<"b", t::Int64> b;
    Field<"s", t::String> s;
  };

  using Item =
      Elem<scan::object | decode::to<Row> | store::assign, encode::value>;

  struct Rows {
    Field<"r", t::Array<Item>> r;
  };

  Document<Rows> doc;
  doc.assign(R"(r=[{a=1.25,b=-9223372036854775808,s="x\n"}])");
  ASSERT_FALSE(parse<toml::Reader<>>(doc));
  ASSERT_EQ(doc->r->size(), 1u);
  EXPECT_EQ(*doc->r->front().a, 1.25);
  EXPECT_EQ(*doc->r->front().b, INT64_MIN);
  EXPECT_EQ(*doc->r->front().s, "x\n");
  doc.assign(R"(r=[{a=1,b=0,s="x"}])");
  auto error = parse<toml::Reader<>>(doc);
  EXPECT_EQ(error.code, ErrorCode::type_mismatch);
  EXPECT_EQ(error.offset, 6u);
  EXPECT_FALSE(doc);
  for (auto input : {R"(r=[{a=1.0,b=9223372036854775808,s="x"}])",
                     R"(r=[{a=1.0,b=0,b=1,s="x"}])"}) {
    doc.assign(input);
    EXPECT_TRUE(parse<toml::Reader<>>(doc));
    EXPECT_FALSE(doc);
  }
}

template <class Reader, class Writer>
void array_boundaries() {
  std::array<std::string_view, 17> labels;
  labels.fill("x\n雪");
  std::array<std::int64_t, 17> ids{};
  for (int i = 0; i < 17; ++i) ids[i] = i % 2 ? -i : 92233720368LL + i;
  for (unsigned n : {0u, 1u, 2u, 9u, 10u, 11u, 16u, 17u}) {
    Payload src;
    *src.name = "data";
    *src.labels = {labels.data(), n};
    *src.ids = {ids.data(), n};
    std::string wire;
    ASSERT_FALSE(dump<Writer>(src, wire));
    Document<Payload> doc;
    doc.assign(wire);
    ASSERT_FALSE(parse<Reader>(doc)) << n;
    auto moved = std::move(doc);
    if constexpr (std::same_as<Reader, bson::Reader<>>) {
      if (n) {
        auto pos =
            wire.find(std::string_view("\x02"
                                       "0\0",
                                       3));
        ASSERT_NE(pos, std::string::npos);
        wire[pos + 1] = '1';
        Document<Payload> invalid;
        invalid.assign(wire);
        EXPECT_TRUE(parse<Reader>(invalid));
        EXPECT_FALSE(invalid);
      }
    }
    wire.assign(wire.size(), '!');
    ASSERT_EQ(moved->labels->size(), n);
    ASSERT_EQ(moved->ids->size(), n);
    for (unsigned i = 0; i < n; ++i) {
      EXPECT_EQ((*moved->ids)[i], ids[i]);
      EXPECT_EQ((*moved->labels)[i], labels[i]);
    }
  }
}

TEST(DocumentViews, ShortArraysAndFallbackKeepDocumentStorage) {
  array_boundaries<bson::Reader<>, bson::Writer<>>();
  array_boundaries<yaml::Reader<>, yaml::Writer<>>();
}

TEST(DocumentViews, FrameCheckpointsSurviveStackGrowth) {
  hosq::detail::GrowableFrames<unsigned> frames;
  for (unsigned i = 0; i < 4; ++i) frames.push_back(i);
  auto shallow = frames;
  for (unsigned i = 4; i < 19; ++i) frames.push_back(i);
  auto deep = frames;
  frames.clear();
  frames = shallow;
  EXPECT_EQ(frames.back(), 3u);
  frames = deep;
  deep.back() = 77;
  for (unsigned i = 19; i > 0; --i) {
    EXPECT_EQ(frames.back(), i - 1);
    frames.pop_back();
  }
  EXPECT_TRUE(frames.empty());
}

}  // namespace
