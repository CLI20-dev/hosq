#include <gtest/gtest.h>

#include <string>
#include <string_view>

#include "hosq/bson/reader.hh"
#include "hosq/bson/writer.hh"
#include "hosq/hosq.hh"
#include "hosq/json/compact_writer.hh"
#include "hosq/json/fast_reader.hh"
#include "hosq/json/simple_reader.hh"
#include "hosq/msgpack/reader.hh"
#include "hosq/msgpack/writer.hh"

namespace {
using namespace hosq;
using namespace std::string_view_literals;
namespace t = hosq::types;
namespace v = hosq::types::value;

template <class W, class T>
auto wire(const T& value) -> std::string {
  std::string output;
  W writer(output);
  EXPECT_TRUE(encode_into(value, writer)) << writer.error().detail;
  return output;
}

struct LegacyPresence {
  t::Try<t::Uint64<"id">> id;
  t::Optional<"nickname", v::String> nickname;
  t::Try<t::Null<"nil">> nil;
};

template <class R, class W>
void check_legacy_presence() {
  Decoder<R> decoder;
  LegacyPresence value;
  v::Mapping<v::String, v::String> empty;
  const auto missing = wire<W>(empty);
  ASSERT_TRUE(decoder.decode_document(value, missing).is_ok());
  EXPECT_FALSE(*value.nickname);

  // Missing optional storage cannot be silently encoded as null by a legacy
  // aggregate. Try itself does not omit members with missing storage.
  std::string invalid_output;
  msgpack::Writer invalid_writer(invalid_output);
  EXPECT_FALSE(encode_into(value, invalid_writer));
  EXPECT_EQ(invalid_writer.error().code, ErrorCode::invalid_object_state);

  struct Present {
    t::String<"nickname"> nickname;
  } present;
  *present.nickname = "a\nb";
  auto present_wire = wire<W>(present);
  ASSERT_TRUE(decoder.decode_document(value, present_wire).is_ok());
  ASSERT_TRUE(*value.nickname);
  EXPECT_EQ(**value.nickname, "a\nb");
  struct IdOnly {
    t::Uint64<"id"> id;
  } id_only;
  *id_only.id = 7;
  auto id_wire = wire<W>(id_only);
  ASSERT_TRUE(decoder.decode_document(value, id_wire).is_ok());
  ASSERT_TRUE(*value.nickname);
  EXPECT_EQ(**value.nickname, "a\nb");
  EXPECT_EQ(wire<json::CompactWriter<>>(value),
            R"({"id":7,"nickname":"a\nb","nil":null})");

  LegacyPresence roundtrip;
  auto encoded = wire<W>(value);
  ASSERT_TRUE(decoder.decode_document(roundtrip, encoded).is_ok());
  EXPECT_EQ(*roundtrip.nickname, *value.nickname);
  EXPECT_EQ(*roundtrip.nil, nullptr);

  struct NullNickname {
    t::Null<"nickname"> nickname;
  } null_nickname;
  auto null_wire = wire<W>(null_nickname);
  EXPECT_EQ(decoder.decode_document(value, null_wire).code,
            ErrorCode::type_mismatch);
  // A new decode clears the reader failure, but Try does not clear unrelated
  // saved fields. Empty text is present, unlike missing optional storage.
  present.nickname->clear();
  present_wire = wire<W>(present);
  ASSERT_TRUE(decoder.decode_document(value, present_wire).is_ok());
  ASSERT_TRUE(*value.nickname);
  EXPECT_TRUE((*value.nickname)->empty());
  EXPECT_EQ(*value.id, 7U);
  EXPECT_EQ(wire<json::CompactWriter<>>(value),
            R"({"id":7,"nickname":"","nil":null})");
}

TEST(TryPresence, LegacyMissingStorageAndExplicitNullRemainDifferent) {
  check_legacy_presence<json::SimpleReader, json::CompactWriter<>>();
  check_legacy_presence<json::FastReader<>, json::CompactWriter<>>();
  check_legacy_presence<msgpack::Reader<>, msgpack::Writer<>>();
  check_legacy_presence<bson::Reader<>, bson::Writer<>>();
}

template <class R>
auto check_duplicate_assignments(std::string_view id_duplicate,
                                 std::string_view nickname_duplicate) -> void {
  LegacyPresence value;
  Decoder<R> decoder;
  EXPECT_EQ(decoder.decode_document(value, id_duplicate).code,
            ErrorCode::duplicate_member);
  EXPECT_EQ(*value.id, 1U);
  EXPECT_EQ(decoder.decode_document(value, nickname_duplicate).code,
            ErrorCode::duplicate_member);
  ASSERT_TRUE(value.nickname->has_value());
  EXPECT_EQ(**value.nickname, "a");
}

TEST(TryPresence, AssignRejectsDuplicateConstantKeysAcrossReaders) {
  constexpr auto id = R"({"id":1,"nil":null,"id":2})"sv;
  constexpr auto nickname = R"({"nickname":"a","nickname":"b"})"sv;
  check_duplicate_assignments<json::SimpleReader>(id, nickname);
  check_duplicate_assignments<json::FastReader<>>(id, nickname);
  check_duplicate_assignments<bson::Reader<>>(
      "\x15\0\0\0\x10id\0\x01\0\0\0\x10id\0\x02\0\0\0\0"sv,
      "\x25\0\0\0\x02nickname\0\x02\0\0\0a\0\x02nickname\0\x02\0\0\0b\0\0"sv);
  check_duplicate_assignments<msgpack::Reader<>>("\x82\xa2id\x01\xa2id\x02"sv,
                                                 "\x82\xa8nickname\xa1"
                                                 "a\xa8nickname\xa1"
                                                 "b"sv);
}

TEST(TryPresence, SecondStorePreservesExistingDecodeError) {
  struct Schema {
    t::Try<t::Int8<"n">> n;
  } value;
  constexpr auto input = R"({"n":1,"n":128})"sv;
  EXPECT_EQ(decode_document_into<json::SimpleReader>(value, input).code,
            ErrorCode::out_of_range);
  EXPECT_EQ(*value.n, 1);
  EXPECT_EQ(decode_document_into<json::FastReader<>>(value, input).code,
            ErrorCode::out_of_range);
  EXPECT_EQ(*value.n, 1);
}

struct Row {
  t::Uint8<"id"> id;
  t::String<"nickname"> nickname;
  t::Null<"nil"> nil;
};
using RowValue =
    Elem<scan::object | decode::to<Row> | store::assign, encode::value>;
struct NestedRows {
  t::Try<t::Array<"rows", RowValue>> rows;
};

TEST(TryPresence, NestedArrayEncodesAfterMissingAndRecoversAfterRangeFailure) {
  Decoder<json::FastReader<>> decoder;
  NestedRows value;
  const auto input =
      R"({"rows":[{"id":1,"nickname":"a\nb","nil":null},{"id":2,"nickname":"","nil":null}]})";
  ASSERT_TRUE(decoder.decode_document(value, input).is_ok());
  ASSERT_TRUE(decoder.decode_document(value, "{}").is_ok());
  ASSERT_EQ(value.rows->size(), 2U);

  const auto msgpack = wire<msgpack::Writer<>>(value);
  NestedRows from_msgpack;
  ASSERT_TRUE(
      decode_document_into<msgpack::Reader<>>(from_msgpack, msgpack).is_ok());
  const auto bson = wire<bson::Writer<>>(from_msgpack);
  NestedRows from_bson;
  ASSERT_TRUE(decode_document_into<bson::Reader<>>(from_bson, bson).is_ok());
  EXPECT_EQ(wire<json::CompactWriter<>>(from_bson), input);

  EXPECT_EQ(
      decoder
          .decode_document(
              value,
              R"({"rows":[{"id":3,"nickname":"","nil":null},{"id":256,"nickname":"","nil":null}]})")
          .code,
      ErrorCode::out_of_range);
  // Failed storage is intentionally not asserted: no transaction is promised.
  // A subsequent valid array must replace it and encode a complete document.
  ASSERT_TRUE(decoder.decode_document(value, R"({"rows":[]})").is_ok());
  EXPECT_TRUE(value.rows->empty());
  EXPECT_EQ(wire<json::CompactWriter<>>(value), R"({"rows":[]})");
}
}  // namespace
