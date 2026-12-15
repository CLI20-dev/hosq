#include <gtest/gtest.h>

#include <string>

#include "../support/cursor_values.hh"
#include "hosq/decoder.hh"
#include "hosq/encoder.hh"
#include "hosq/field.hh"
#include "hosq/format/json/simple_reader.hh"
#include "hosq/format/json/simple_writer.hh"
#include "hosq/types.hh"

namespace {
namespace t = hosq::types;
using Writer = hosq::json::SimpleWriter<>;

struct Record {
  hosq::Field<"name", cursor_test::Text> name;
  hosq::Field<"ids", cursor_test::List<t::Int64>> ids;
};

TEST(SimpleJson, RoundTripUsesTokenProtocol) {
  const std::string input = R"({"name":"a\n\"b","ids":[1,-2]})";
  Record row;
  ASSERT_FALSE(hosq::detail::parse_value<hosq::json::SimpleReader>(row, input));
  std::string output;
  const auto writer_error = hosq::dump<Writer>(row, output);
  ASSERT_FALSE(writer_error) << writer_error.detail;
  EXPECT_EQ(output, input);
}

TEST(SimpleJson, ReportsInvalidUtf8AndResetsForAnotherDocument) {
  Record row;
  *row.name = std::string(1, static_cast<char>(0xff));
  std::string output;
  Writer writer(output);
  EXPECT_TRUE(hosq::detail::dump_to_writer(row, writer));
  EXPECT_EQ(writer.error().code, hosq::ErrorCode::invalid_utf8);
  EXPECT_EQ(writer.error().path,
            (hosq::ErrorPath{hosq::PathSegment::field("name")}));

  output.clear();
  writer.reset();
  EXPECT_TRUE(writer.error().path.empty());
  *row.name = "";
  ASSERT_FALSE(hosq::detail::dump_to_writer(row, writer));
  EXPECT_EQ(output, R"({"name":"","ids":[]})");
}

TEST(SimpleJson, EnforcesWriterDepthLimit) {
  std::string output;
  hosq::json::SimpleWriter<1> writer(output);
  (void)writer.write(
      {.length = 0, .type = hosq::TokenType::ArrayBegin, .context = 0});
  (void)writer.write(
      {.length = 0, .type = hosq::TokenType::ObjectBegin, .context = 0});
  EXPECT_EQ(writer.error().code, hosq::ErrorCode::depth_limit_exceeded);
}

}  // namespace
