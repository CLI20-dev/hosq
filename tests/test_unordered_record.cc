#include <gtest/gtest.h>

#include <string>
#include <string_view>
#include <type_traits>

#include "hosq/bson/reader.hh"
#include "hosq/hosq.hh"
#include "hosq/json/compact_writer.hh"
#include "hosq/json/fast_reader.hh"
#include "hosq/json/simple_reader.hh"
#include "hosq/msgpack/reader.hh"
#include "hosq/toml/reader.hh"

namespace {
using namespace hosq;
using namespace std::string_view_literals;
namespace t = hosq::types;
namespace v = hosq::types::value;

struct Fields {
  t::Int8<"x"> x;
  t::Optional<"y", v::Int8> y;
  t::Int8<"z"> z;
};
using Record = v::Record<Fields>;
static_assert(std::same_as<
              Record, Elem<scan::object | decode::record<Fields> | store::assign,
                           encode::value>>);

struct RecordInputs {
  std::string_view reordered, absent, missing, empty, duplicate_required,
      duplicate_optional;
};

template <class R>
auto check_record(RecordInputs input) -> void {
  Decoder<R> decoder;
  Record record;
  ASSERT_TRUE(decoder.decode_document(record, input.reordered).is_ok());
  EXPECT_EQ(*record->x, 1);
  EXPECT_EQ(*record->y, 2);
  EXPECT_EQ(*record->z, 3);

  std::string output;
  json::CompactWriter writer(output);
  ASSERT_TRUE(encode_into(record, writer));
  EXPECT_EQ(output, R"({"x":1,"y":2,"z":3})");

  ASSERT_TRUE(decoder.decode_document(record, input.absent).is_ok());
  EXPECT_FALSE(record->y->has_value());
  EXPECT_EQ(*record->x, 4);

  EXPECT_EQ(decoder.decode_document(record, input.missing).code,
            ErrorCode::missing_required);
  EXPECT_EQ(decoder.decode_document(record, input.empty).code,
            ErrorCode::missing_required);
  EXPECT_EQ(decoder.decode_document(record, input.duplicate_required).code,
            ErrorCode::duplicate_member);
  EXPECT_EQ(decoder.decode_document(record, input.duplicate_optional).code,
            ErrorCode::duplicate_member);
}

TEST(UnorderedRecord, JsonMatchesDecodedKeys) {
  constexpr RecordInputs inputs{R"({"z":3,"\u0079":2,"x":1})",
                                R"({"z":5,"x":4})",
                                R"({"y":2,"x":1})",
                                "{}",
                                R"({"x":1,"z":3,"\u0078":4})",
                                R"({"y":2,"x":1,"y":4})"};
  check_record<json::SimpleReader>(inputs);
  check_record<json::FastReader<>>(inputs);
}

TEST(UnorderedRecord, BsonDocuments) {
  check_record<bson::Reader<>>(
      {"\x1a\0\0\0\x10z\0\x03\0\0\0\x10y\0\x02\0\0\0\x10x\0\x01\0\0\0\0"sv,
       "\x13\0\0\0\x10z\0\x05\0\0\0\x10x\0\x04\0\0\0\0"sv,
       "\x0c\0\0\0\x10x\0\x01\0\0\0\0"sv, "\x05\0\0\0\0"sv,
       "\x13\0\0\0\x10x\0\x01\0\0\0\x10x\0\x04\0\0\0\0"sv,
       "\x13\0\0\0\x10y\0\x02\0\0\0\x10y\0\x04\0\0\0\0"sv});
}

TEST(UnorderedRecord, MessagePackMaps) {
  check_record<msgpack::Reader<>>({"\x83\xa1z\x03\xa1y\x02\xa1x\x01"sv,
                                   "\x82\xa1z\x05\xa1x\x04"sv, "\x81\xa1x\x01"sv,
                                   "\x80"sv, "\x82\xa1x\x01\xa1x\x04"sv,
                                   "\x82\xa1y\x02\xa1y\x04"sv});
}

TEST(UnorderedRecord, TomlTables) {
  check_record<toml::Reader<>>({"z=3\n\"\\u0079\"=2\nx=1", "z=5\nx=4", "x=1", "",
                                "x=1\nx=4", "y=2\ny=4"});
}

TEST(UnorderedRecord, ReportsMissingFieldAtObjectEndAndPreservesValueErrors) {
  struct Root {
    t::Array<"items", Record> items;
  } root;
  Decoder<json::FastReader<>> decoder;
  constexpr auto input = R"({"items":[{"z":3,"x":1},{"x":2}]})"sv;
  const auto error = decoder.decode_document(root, input);
  EXPECT_EQ(error.code, ErrorCode::missing_required);
  EXPECT_EQ(error.offset, input.rfind("}]"));
  EXPECT_EQ(error.detail, "z");

  Record record;
  EXPECT_EQ(decoder.decode_document(record, R"({"w":0})").code,
            ErrorCode::unknown_member);
  EXPECT_EQ(decoder.decode_document(record, R"({"y":null})").code,
            ErrorCode::type_mismatch);
  EXPECT_EQ(decoder.decode_document(record, R"({"x":128})").code,
            ErrorCode::out_of_range);
  EXPECT_EQ(decoder.decode_document(record, R"({"x":1,"x":"bad"})").code,
            ErrorCode::duplicate_member);
  EXPECT_EQ(decoder.decode_document(record, "[]").code,
            ErrorCode::type_mismatch);
  const auto truncated = decoder.decode_document(record, R"({"x":1)");
  EXPECT_TRUE(truncated.has_error());
  EXPECT_NE(truncated.code, ErrorCode::missing_required);
}

TEST(UnorderedRecord, RequiredOnlyRecordFeedsValidationBeforeStorage) {
  struct Bounds {
    t::Int8<"low"> low;
    t::Int8<"high"> high;
  };
  constexpr auto ordered = [](const Bounds& bounds) {
    return *bounds.low <= *bounds.high;
  };
  Elem<scan::object | decode::record<Bounds> | validate::predicate<ordered> |
           store::assign,
       encode::value>
      bounds;
  Decoder<json::SimpleReader> decoder;
  ASSERT_TRUE(decoder.decode_document(bounds, R"({"high":3,"low":1})").is_ok());
  EXPECT_EQ(decoder.decode_document(bounds, R"({"high":1,"low":3})").code,
            ErrorCode::validation_failed);
}

TEST(UnorderedRecord, OptionalOnlyRecordDistinguishesPresentNullFromAbsence) {
  struct Fields {
    t::Optional<"n", v::Null> n;
  };
  v::Record<Fields> record;
  Decoder<json::SimpleReader> decoder;
  ASSERT_TRUE(decoder.decode_document(record, R"({"n":null})").is_ok());
  EXPECT_TRUE(record->n->has_value());
  ASSERT_TRUE(decoder.decode_document(record, "{}").is_ok());
  EXPECT_FALSE(record->n->has_value());
}
}  // namespace
