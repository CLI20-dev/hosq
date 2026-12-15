#include <gtest/gtest.h>

#include <string>

#include "hosq/format/bson/reader.hh"
#include "hosq/format/bson/writer.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/format/json/simple_reader.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/format/msgpack/reader.hh"
#include "hosq/format/msgpack/writer.hh"
#include "hosq/hosq.hh"
#include "support/cursor_values.hh"

namespace {

using namespace hosq;
namespace t = hosq::types;

template <class W, class T>
auto wire(const T& value) -> std::string {
  std::string output;
  const auto writer_error = hosq::dump<W>(value, output);
  EXPECT_FALSE(writer_error) << writer_error.detail;
  return output;
}

struct OptionalFields {
  hosq::Optional<"id", t::Uint64> id;
  hosq::Optional<"nickname", cursor_test::Text> nickname;
  hosq::Optional<"nil", t::Null> nil;
};

template <class R, class W>
void check_optional_presence() {
  hosq::detail::Decoder<R> decoder;
  OptionalFields value;
  t::Mapping<cursor_test::Text, cursor_test::Text> empty;
  const auto missing = wire<W>(empty);
  ASSERT_TRUE(decoder.decode_document(value, missing).is_ok());
  EXPECT_FALSE(*value.nickname);

  EXPECT_EQ(wire<W>(value), missing);

  struct Present {
    hosq::Field<"nickname", cursor_test::Text> nickname;
  } present;

  *present.nickname = "a\nb";
  auto present_wire = wire<W>(present);
  ASSERT_TRUE(decoder.decode_document(value, present_wire).is_ok());
  ASSERT_TRUE(*value.nickname);
  EXPECT_EQ(*value.nickname, "a\nb");

  struct IdOnly {
    hosq::Field<"id", t::Uint64> id;
  } id_only;

  *id_only.id = 7;
  auto id_wire = wire<W>(id_only);
  ASSERT_TRUE(decoder.decode_document(value, id_wire).is_ok());
  ASSERT_TRUE(*value.nickname);
  EXPECT_EQ(*value.nickname, "a\nb");
  *value.nil = nullptr;
  EXPECT_EQ(wire<json::CompactWriter<>>(value),
            R"({"id":7,"nickname":"a\nb","nil":null})");

  OptionalFields roundtrip;
  auto encoded = wire<W>(value);
  ASSERT_TRUE(decoder.decode_document(roundtrip, encoded).is_ok());
  EXPECT_EQ(*roundtrip.nickname, *value.nickname);
  EXPECT_EQ(*roundtrip.nil, nullptr);

  struct NullNickname {
    hosq::Field<"nickname", t::Null> nickname;
  } null_nickname;

  *null_nickname.nickname = nullptr;
  auto null_wire = wire<W>(null_nickname);
  (*value.nickname).reset();
  EXPECT_EQ(decoder.decode_document(value, null_wire).code,
            ErrorCode::type_mismatch);
  // A new decode clears the reader failure, and retains unrelated
  // saved fields. Empty text is present, unlike missing optional storage.
  present.nickname->clear();
  present_wire = wire<W>(present);
  (*value.nickname).reset();
  ASSERT_TRUE(decoder.decode_document(value, present_wire).is_ok());
  ASSERT_TRUE(*value.nickname);
  EXPECT_EQ(*value.nickname, "");
  EXPECT_EQ(*value.id, 7U);
  EXPECT_EQ(wire<json::CompactWriter<>>(value),
            R"({"id":7,"nickname":"","nil":null})");
}

TEST(OptionalPresence, MissingStorageAndExplicitNullRemainDifferent) {
  check_optional_presence<json::SimpleReader, json::CompactWriter<>>();
  check_optional_presence<json::FastReader<>, json::CompactWriter<>>();
  check_optional_presence<msgpack::Reader<>, msgpack::Writer<>>();
  check_optional_presence<bson::Reader<>, bson::Writer<>>();
}

struct Row {
  hosq::Field<"id", t::Uint8> id;
  hosq::Field<"nickname", cursor_test::Text> nickname;
  hosq::Field<"nil", t::Null> nil;
};

using RowValue =
    Elem<scan::object | decode::to<Row> | store::assign, encode::value>;

struct NestedRows {
  hosq::Optional<"rows", cursor_test::List<RowValue>> rows;
};

TEST(OptionalPresence,
     NestedArrayEncodesAfterMissingAndRecoversAfterRangeFailure) {
  hosq::detail::Decoder<json::FastReader<>> decoder;
  NestedRows value;
  const auto input =
      R"({"rows":[{"id":1,"nickname":"a\nb","nil":null},{"id":2,"nickname":"","nil":null}]})";
  ASSERT_TRUE(decoder.decode_document(value, input).is_ok());
  ASSERT_TRUE(decoder.decode_document(value, "{}").is_ok());
  const auto& rows = *value.rows;
  if (!rows) FAIL() << "expected decoded rows";
  ASSERT_EQ(rows->size(), 2U);

  const auto msgpack = wire<msgpack::Writer<>>(value);
  NestedRows from_msgpack;
  ASSERT_TRUE(hosq::detail::parse_value<msgpack::Reader<>>(from_msgpack, msgpack)
                  .is_ok());
  const auto bson = wire<bson::Writer<>>(from_msgpack);
  NestedRows from_bson;
  ASSERT_TRUE(
      hosq::detail::parse_value<bson::Reader<>>(from_bson, bson).is_ok());
  EXPECT_EQ(wire<json::CompactWriter<>>(from_bson), input);

  (*value.rows).reset();
  EXPECT_EQ(
      decoder
          .decode_document(
              value,
              R"({"rows":[{"id":3,"nickname":"","nil":null},{"id":256,"nickname":"","nil":null}]})")
          .code,
      ErrorCode::out_of_range);
  // Failed storage is intentionally not asserted: no transaction is promised.
  // Clear the field explicitly before decoding a subsequent document.
  (*value.rows).reset();
  ASSERT_TRUE(decoder.decode_document(value, R"({"rows":[]})").is_ok());
  if (!rows) FAIL() << "expected decoded rows";
  EXPECT_TRUE(rows->empty());
  EXPECT_EQ(wire<json::CompactWriter<>>(value), R"({"rows":[]})");
}

}  // namespace
