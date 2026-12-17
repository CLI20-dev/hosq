#include <gtest/gtest.h>

#include <string>

#include "../support/cursor_values.hh"
#include "hosq/decoder.hh"
#include "hosq/document.hh"
#include "hosq/encoder.hh"
#include "hosq/field.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/types.hh"

namespace {
namespace t = hosq::types;
using Writer = hosq::json::Writer<>;

struct Record {
  hosq::Field<"name", cursor_test::Text> name;
  hosq::Field<"ids", cursor_test::List<t::Int64>> ids;
};

TEST(JsonWriter, CompactByDefault) {
  const std::string input = R"({"name":"a\n\"b","ids":[1,-2]})";
  Record row;
  ASSERT_FALSE(hosq::detail::parse_value<hosq::json::Reader<>>(row, input));
  std::string output;
  const auto writer_error = hosq::dump<Writer>(row, output);
  ASSERT_FALSE(writer_error) << writer_error.detail;
  EXPECT_EQ(output, input);
}

using Pretty = hosq::json::Writer<hosq::json::WriterOptions{.pretty = true}>;

TEST(JsonWriter, PrettyTypedAndDomAgree) {
  struct Row {
    hosq::Field<"name", t::String> name;
    hosq::Field<"ids", t::Array<t::Int64>> ids;
  };

  constexpr auto input = R"({"name":"a\n\"b","ids":[1,-2]})";
  constexpr auto expected = R"({
  "name": "a\n\"b",
  "ids": [
    1,
    -2
  ]
})";
  auto check = [&]<class T>(hosq::Document<T>& doc) -> void {
    doc.assign(input);
    ASSERT_FALSE(hosq::parse<hosq::json::Reader<>>(doc));
    std::string output;
    ASSERT_FALSE(hosq::dump<Pretty>(doc, output));
    EXPECT_EQ(output, expected);
    output.clear();
    ASSERT_FALSE(hosq::dump<Writer>(doc, output));
    EXPECT_EQ(output, input);
  };
  hosq::Document<Row> typed;
  hosq::Document<> dom;
  check(typed);
  check(dom);
}

TEST(JsonWriter, IndentWidthAndTabs) {
  hosq::Document<> doc;
  doc.assign(R"({"a":[1]})");
  ASSERT_FALSE(hosq::parse<hosq::json::Reader<>>(doc));
  using namespace hosq::json;
  using Tabs =
      hosq::json::Writer<WriterOptions{.pretty = true, .indent_width = 1, .indent_char = '\t'}>;
  using Spaces = hosq::json::Writer<WriterOptions{.pretty = true, .indent_width = 4}>;
  std::string out;
  ASSERT_FALSE(hosq::dump<Tabs>(doc, out));
  EXPECT_EQ(out, "{\n\t\"a\": [\n\t\t1\n\t]\n}");
  out.clear();
  ASSERT_FALSE(hosq::dump<Spaces>(doc, out));
  EXPECT_EQ(out, "{\n    \"a\": [\n        1\n    ]\n}");
}

TEST(JsonWriter, PrettyKeepsEmptyContainersInline) {
  hosq::Document<> doc;
  doc.assign(R"([{},[],{"a\"b":[null,true]}])");
  ASSERT_FALSE(hosq::parse<hosq::json::Reader<>>(doc));
  std::string output;
  ASSERT_FALSE(hosq::dump<Pretty>(doc, output));
  EXPECT_EQ(output, R"([
  {},
  [],
  {
    "a\"b": [
      null,
      true
    ]
  }
])");
  using Shallow = hosq::json::Writer<hosq::json::WriterOptions{.max_depth = 2, .pretty = true}>;
  output.clear();
  EXPECT_EQ(hosq::dump<Shallow>(doc, output).code, hosq::ErrorCode::depth_limit_exceeded);
}

TEST(JsonWriter, ReportsInvalidUtf8AndResetsForAnotherDocument) {
  Record row;
  *row.name = std::string(1, static_cast<char>(0xff));
  std::string output;
  Writer writer(output);
  EXPECT_TRUE(hosq::detail::dump_to_writer(row, writer));
  EXPECT_EQ(writer.error().code, hosq::ErrorCode::invalid_utf8);
  EXPECT_EQ(writer.error().path, (hosq::ErrorPath{hosq::PathSegment::field("name")}));

  output.clear();
  writer.reset();
  EXPECT_TRUE(writer.error().path.empty());
  *row.name = "";
  ASSERT_FALSE(hosq::detail::dump_to_writer(row, writer));
  EXPECT_EQ(output, R"({"name":"","ids":[]})");
}

TEST(JsonWriter, EnforcesWriterDepthLimit) {
  std::string output;
  hosq::json::Writer<1> writer(output);
  (void)writer.write({.length = 0, .type = hosq::TokenType::ArrayBegin, .context = 0});
  (void)writer.write({.length = 0, .type = hosq::TokenType::ObjectBegin, .context = 0});
  EXPECT_EQ(writer.error().code, hosq::ErrorCode::depth_limit_exceeded);
}

}  // namespace
