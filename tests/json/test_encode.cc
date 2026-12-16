#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "../support/cursor_values.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/hosq.hh"

using namespace std::string_view_literals;
using namespace hosq;

namespace {

using TT = TokenType;
using JTC = JsonTokenContext;

template <class W>
auto write_scalar(W& writer, std::string_view content, JTC context) -> bool {
  auto buffer = writer.write(WriteRequest{
      .length = content.size(),
      .type = TT::Scalar,
      .context = static_cast<std::uint8_t>(context),
  });
  if (writer.error().has_error()) return false;
  std::copy(content.begin(), content.end(), buffer.data());
  return writer.commit(content.size());
}

struct WriteJsonString {
  template <class Context>
  auto operator()(std::string_view value, Context& ctx) const -> void {
    write_scalar(ctx.writer(), value, JTC::string);
  }
};

struct WriteJsonLiteral {
  template <class Context>
  auto operator()(std::string_view value, Context& ctx) const -> void {
    write_scalar(ctx.writer(), value, JTC::literal);
  }

  template <class Context>
  auto operator()(const std::string& value, Context& ctx) const -> void {
    write_scalar(ctx.writer(), value, JTC::literal);
  }
};

template <StringLiteral Name>
struct WriteJsonKey {
  template <class Context>
  auto operator()(std::monostate, Context& ctx) const -> void {
    write_scalar(ctx.writer(), Name.view(), JTC::string);
  }
};

template <StringLiteral Name>
using Key = Elem<noop_decoder, step<WriteJsonKey<Name>>>;

using StringValue = Elem<scan::scalar | decode::string_view | store::once,
                         encode::string_view | step<WriteJsonString>>;

template <class T>
using NumberValue = Elem<scan::scalar | decode::detail::number<T> | store::once,
                         encode::number<T> | step<WriteJsonLiteral>>;

struct User {
  Entry<Key<"id">, NumberValue<int>> id;
  Entry<Key<"name">, StringValue> name;
  Entry<Key<"age">, NumberValue<int>> age;
};

}  // namespace

TEST(EncodeJson, EncodesTopLevelElement) {
  NumberValue<int> value;
  value.value() = 42;

  std::string output;

  ASSERT_FALSE(hosq::dump<json::CompactWriter<>>(value, output));
  EXPECT_EQ(output, "42");
}

TEST(EncodeJson, EncodesObjectSchema) {
  User user;
  *user.id = 7;
  *user.name = "Alice"sv;
  *user.age = 30;

  std::string output;

  ASSERT_FALSE(hosq::dump<json::CompactWriter<>>(user, output));
  EXPECT_EQ(output, R"({"id":7,"name":"Alice","age":30})");
}

TEST(EncodeJson, CanEncodeIntoExistingWriterStream) {
  User user;
  *user.id = 1;
  *user.name = "Bob"sv;
  *user.age = 41;

  std::string output;
  json::CompactWriter writer{output};

  (void)writer.write({.length = 0, .type = TT::ArrayBegin, .context = 0});
  ASSERT_FALSE(writer.error().has_error());
  ASSERT_TRUE(hosq::detail::Encoder<json::CompactWriter<>>::encode_to_writer(user, writer));
  (void)writer.write({.length = 0, .type = TT::ArrayEnd, .context = 0});
  ASSERT_FALSE(writer.error().has_error());
  (void)writer.write({.length = 0, .type = TT::End, .context = 0});
  ASSERT_FALSE(writer.error().has_error());

  EXPECT_EQ(output, R"([{"id":1,"name":"Bob","age":41}])");
}

namespace {

struct IntegerArrayRecord {
  hosq::Field<"name", cursor_test::Text> name;
  hosq::Field<"ints", cursor_test::List<types::Int32>> ints;
};

template <class Row>
using Rows =
    Elem<scan::array | decode::detail::collect<scan::object | decode::to<Row>> | store::assign,
         encode::value>;

struct EncodeFortyTwo {
  template <class Ctx>
  auto operator()(std::int32_t, Ctx& ctx) const -> void {
    (void)write_scalar(ctx.writer(), "42", JTC::literal);
  }
};

}  // namespace

TEST(EncodeJson, RecordCursorMatchesTokenWriterWithRaggedIntegerArrays) {
  Rows<IntegerArrayRecord> rows;
  for (const int length : {0, 1, 23, 75, 1200, 0}) {
    IntegerArrayRecord row;
    *row.name = length == 75 ? "escape\n and \"quote\"" : "short";
    *row.ints = std::vector<std::int32_t>(length, -10000);
    if (length == 23) row.ints->back() = std::numeric_limits<std::int32_t>::min();
    rows.value().push_back(std::move(row));
  }
  std::string specialized;
  ASSERT_FALSE(hosq::dump<json::CompactWriter<>>(rows, specialized));
  std::string generic;
  json::CompactWriter token_writer{generic};
  ASSERT_TRUE(hosq::detail::encode_native_value(rows.value(), token_writer));
  EXPECT_EQ(specialized, generic);
}

TEST(EncodeJson, RecordIntegerArrayRetainsArrayDepthAndFailurePath) {
  Rows<IntegerArrayRecord> rows;
  rows.value().resize(1);
  *rows.value().front().name = "here";
  *rows.value().front().ints = std::vector<std::int32_t>{1};
  std::string specialized;
  const auto writer_error = hosq::dump<json::CompactWriter<2>>(rows, specialized);
  EXPECT_TRUE(writer_error);
  std::string generic;
  json::CompactWriter<2> token_writer{generic};
  EXPECT_FALSE(hosq::detail::encode_native_value(rows.value(), token_writer));
  EXPECT_EQ(writer_error.code, ErrorCode::depth_limit_exceeded);
  EXPECT_EQ(writer_error.path, token_writer.error().path);
  EXPECT_EQ(writer_error.offset, token_writer.error().offset);
  EXPECT_EQ(specialized, generic);
}

TEST(EncodeJson, RecordIntegerArrayRetainsInvalidStringAndFailurePath) {
  Rows<IntegerArrayRecord> rows;
  rows.value().resize(2);
  *rows.value()[0].name = "valid";
  *rows.value()[0].ints = std::vector<std::int32_t>{1};
  *rows.value()[1].name = std::string(1, static_cast<char>(0xFF));
  *rows.value()[1].ints = std::vector<std::int32_t>{2};

  std::string specialized;
  const auto writer_error = hosq::dump<json::CompactWriter<>>(rows, specialized);
  EXPECT_TRUE(writer_error);
  std::string generic;
  json::CompactWriter token_writer{generic};
  EXPECT_FALSE(hosq::detail::encode_native_value(rows.value(), token_writer));
  EXPECT_EQ(writer_error.code, ErrorCode::invalid_utf8);
  EXPECT_EQ(writer_error.path, token_writer.error().path);
  EXPECT_EQ(writer_error.offset, token_writer.error().offset);
  EXPECT_EQ(specialized, generic);
}

TEST(EncodeJson, RecordArrayStillRunsCustomIntegerElementEncoder) {
  using Custom = Elem<scan::scalar | decode::detail::number<std::int32_t> | store::assign,
                      step<EncodeFortyTwo>>;

  struct Record {
    hosq::Field<"ints", cursor_test::List<Custom>> ints;
  };

  Rows<Record> rows;
  rows.value().resize(1);
  *rows.value()[0].ints = std::vector<std::int32_t>{1, 2};
  std::string output;
  ASSERT_FALSE(hosq::dump<json::CompactWriter<>>(rows, output));
  EXPECT_EQ(output, R"([{"ints":[42,42]}])");
}

TEST(EncodeJson, RecordArraySnapshotsStringAliasedWithOutput) {
  Rows<IntegerArrayRecord> rows;
  rows.value().resize(1);
  *rows.value()[0].name = "start";
  *rows.value()[0].ints = std::vector<std::int32_t>{-1, 2};
  std::string& output = (*rows.value()[0].name);
  ASSERT_FALSE(hosq::dump<json::CompactWriter<>>(rows, output));
  EXPECT_EQ(output, R"(start[{"name":"start","ints":[-1,2]}])");
}

TEST(EncodeJson, RecordWriterIntegerPairsKeepSignsAndDecimalWidths) {
  struct Record {
    hosq::Field<"signed", cursor_test::List<types::Int32>> signed_values;
    hosq::Field<"unsigned", cursor_test::List<types::Uint64>> unsigned_values;
  };

  Rows<Record> rows;
  for (int repeat = 0; repeat < 20; ++repeat) {
    auto& row = rows.value().emplace_back();
    *row.signed_values = std::vector<std::int32_t>{std::numeric_limits<std::int32_t>::min(),
                                                   -10000,
                                                   -9999,
                                                   -1000,
                                                   -999,
                                                   -100,
                                                   -99,
                                                   -10,
                                                   -9,
                                                   -1,
                                                   0,
                                                   9,
                                                   10,
                                                   99,
                                                   100,
                                                   999,
                                                   1000,
                                                   9999,
                                                   10000,
                                                   std::numeric_limits<std::int32_t>::max()};
    *row.unsigned_values = std::vector<std::uint64_t>{
        0, 9, 10, 99, 100, 999, 1000, 9999, 10000, std::numeric_limits<std::uint64_t>::max()};
  }
  std::string specialized;
  ASSERT_FALSE(hosq::dump<json::CompactWriter<>>(rows, specialized));
  std::string generic;
  json::CompactWriter token_writer{generic};
  ASSERT_TRUE(hosq::detail::encode_native_value(rows.value(), token_writer));
  EXPECT_EQ(specialized, generic);
}
