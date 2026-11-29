#include <gtest/gtest.h>

#include "hosq/bson/reader.hh"
#include "hosq/bson/writer.hh"
#include "hosq/hosq.hh"
#include "hosq/json/compact_writer.hh"
#include "hosq/json/fast_reader.hh"
#include "hosq/json/simple_reader.hh"
#include "hosq/msgpack/reader.hh"
#include "hosq/msgpack/writer.hh"
#include "hosq/toml/reader.hh"
#include "hosq/toml/writer.hh"

namespace {
using namespace hosq;
namespace v = types::value;
struct Fields {
  types::Int32<"id"> id;
};
using Capture = v::Record<Fields, unknown::Capture>;
using Skip = v::Record<Fields, unknown::Skip>;
using Reject = v::Record<Fields>;
struct Complete {
  types::Array<"extra", v::String> extra;
  types::Int32<"id"> id;
  types::Bool<"flag"> flag;
};
struct Emitted {
  types::Int32<"id"> id;
  types::Array<"extra", v::String> extra;
  types::Bool<"flag"> flag;
};

template <class Reader, class Writer>
auto CheckPolicies() -> void {
  Complete original;
  *original.extra = {"x", "雪"};
  *original.id = 17;
  *original.flag = true;
  Capture record;
  {
    std::string input;
    Writer writer{input};
    ASSERT_TRUE(encode_into(original, writer));
    Skip projection;
    const auto projected = decode_document_into<Reader>(projection, input);
    ASSERT_TRUE(projected.is_ok()) << projected.detail;
    EXPECT_EQ(*projection->fields.id, 17);
    Reject strict;
    EXPECT_EQ(decode_document_into<Reader>(strict, input).code,
              ErrorCode::unknown_member);
    ASSERT_TRUE(decode_document_into<Reader>(record, input).is_ok());
    ASSERT_EQ(record->unknown.remainder.size(), 2u);
    EXPECT_EQ(record->unknown.remainder.entries()[0].first, "extra");
  }
  *record->fields.id = 42;
  std::string output;
  Writer writer{output};
  ASSERT_TRUE(encode_into(record, writer));
  Emitted back;
  ASSERT_TRUE(decode_document_into<Reader>(back, output).is_ok());
  EXPECT_EQ(*back.id, 42);
  EXPECT_EQ(*back.extra, *original.extra);
  EXPECT_TRUE(*back.flag);
}

TEST(UnknownMembers, RoundTripsOwnedRemainderThroughAllWriters) {
  CheckPolicies<json::FastReader<>, json::CompactWriter<>>();
  CheckPolicies<json::SimpleReader, json::CompactWriter<>>();
  CheckPolicies<bson::Reader<>, bson::Writer<>>();
  CheckPolicies<msgpack::Reader<>, msgpack::Writer<>>();
  CheckPolicies<toml::Reader<>, toml::Writer<>>();
}

template <class Reader>
auto Invalid(std::string_view input, ErrorCode code) -> void {
  Capture capture;
  Skip skip;
  EXPECT_EQ(decode_document_into<Reader>(capture, input).code, code);
  EXPECT_EQ(decode_document_into<Reader>(skip, input).code, code);
}

TEST(UnknownMembers, JsonValidatesEveryUnknownKeyAndValue) {
  using R = json::FastReader<>;
  Invalid<R>(R"({"ext":{"x":1,"\u0078":2},"id":1})",
             ErrorCode::duplicate_member);
  Invalid<R>(R"({"x":1,"\u0078":2,"id":1})", ErrorCode::duplicate_member);
  Invalid<R>(R"({"id":1,"\u0069d":2})", ErrorCode::duplicate_member);
  Invalid<R>(R"({"ext":[{"a":"\uD800"}],"id":1})", ErrorCode::invalid_escape);
  Invalid<R>(R"({"ext":[{"a":1e}],"id":1})", ErrorCode::invalid_number);
  Invalid<R>(R"({"ext":{"\q":0},"id":1})", ErrorCode::invalid_escape);
  Invalid<R>(std::string("{\"ext\":[\"") + char(0xff) + "\"],\"id\":1}",
             ErrorCode::invalid_escape);
  Invalid<json::FastReader<2>>(R"({"ext":[[]],"id":1})",
                               ErrorCode::depth_limit_exceeded);
  Invalid<R>(R"({"ext":{},"id":1} true)", ErrorCode::trailing_data);
  Invalid<R>(R"({"extra":true})", ErrorCode::missing_required);
  Invalid<R>(R"({"id":"wrong"})", ErrorCode::type_mismatch);
}

TEST(UnknownMembers, JsonKeepsNumericSpellingAndReplacesPreviousRemainder) {
  Capture record;
  ASSERT_TRUE(decode_document_into<json::FastReader<>>(
                  record, R"({"x":[1e+999, -0],"\u0069d":1})")
                  .is_ok());
  std::string output;
  json::CompactWriter writer{output};
  ASSERT_TRUE(encode_into(record, writer));
  EXPECT_EQ(output, R"({"id":1,"x":[1e+999,-0]})");
  ASSERT_TRUE(
      decode_document_into<json::FastReader<>>(record, R"({"id":2})").is_ok());
  EXPECT_TRUE(record->unknown.remainder.empty());
}

TEST(UnknownMembers,
     EditedRemainderCannotOverwriteDeclaredMemberOrChangeFormat) {
  Capture record;
  ASSERT_TRUE(decode_document_into<json::FastReader<>>(
                  record, R"({"id":1,"extra":null})")
                  .is_ok());
  std::string output;
  msgpack::Writer other{output};
  EXPECT_FALSE(encode_into(record, other));
  EXPECT_EQ(other.error().code, ErrorCode::unsupported_type);
  record->unknown.remainder.entries()[0].first = "id";
  output.clear();
  json::CompactWriter writer{output};
  EXPECT_FALSE(encode_into(record, writer));
  EXPECT_EQ(writer.error().code, ErrorCode::duplicate_member);
}

TEST(UnknownMembers, NestedRecordOwnsItsPolicy) {
  struct Outer {
    types::Field<"inner", Capture> inner;
    types::Int32<"tail"> tail;
  };
  v::Record<Outer, unknown::Skip> outer;
  ASSERT_TRUE(
      decode_document_into<json::FastReader<>>(
          outer, R"({"discard":true,"inner":{"id":1,"keep":"yes"},"tail":2})")
          .is_ok());
  EXPECT_EQ(*outer->fields.tail, 2);
  std::string output;
  json::CompactWriter writer{output};
  ASSERT_TRUE(encode_into(outer, writer));
  EXPECT_EQ(output, R"({"inner":{"id":1,"keep":"yes"},"tail":2})");
}

TEST(UnknownMembers, ExistingKeyDispatchHandlesKnownValues) {
  struct Projection {
    Try<types::Int32<"id">> id;
    types::Optional<"text", v::String> text;
  };
  v::Record<Projection, unknown::Skip> projection;
  ASSERT_TRUE(decode_document_into<json::FastReader<>>(
                  projection, R"({"text":"ok","more":true,"id":17})")
                  .is_ok());
  EXPECT_EQ(*projection->fields.id, 17);
  EXPECT_EQ(**projection->fields.text, "ok");
}

TEST(UnknownMembers, EmptyProjectionAndWriterDepthLimits) {
  struct Empty {};
  v::Record<Empty, unknown::Capture> extensions;
  ASSERT_TRUE(
      decode_document_into<json::FastReader<>>(extensions, R"({"x":{"a":[]}})")
          .is_ok());
  std::string json_text;
  json::CompactWriter<2> json_writer{json_text};
  EXPECT_FALSE(encode_into(extensions, json_writer));
  EXPECT_EQ(json_writer.error().code, ErrorCode::depth_limit_exceeded);

  auto check_limit = []<class R, class W, class Limited>() {
    struct Full {
      types::Array<"x", v::Array<v::String>> x;
    } full;
    *full.x = {{"text"}};
    std::string input;
    W source{input};
    ASSERT_TRUE(encode_into(full, source));
    v::Record<Empty, unknown::Capture> captured;
    ASSERT_TRUE(decode_document_into<R>(captured, input).is_ok());
    std::string output;
    Limited writer{output};
    EXPECT_FALSE(encode_into(captured, writer));
    EXPECT_EQ(writer.error().code, ErrorCode::depth_limit_exceeded);
  };
  check_limit
      .template operator()<bson::Reader<>, bson::Writer<>, bson::Writer<2>>();
  check_limit.template
  operator()<msgpack::Reader<>, msgpack::Writer<>, msgpack::Writer<2>>();
  check_limit
      .template operator()<toml::Reader<>, toml::Writer<>, toml::Writer<2>>();
}

auto Bytes(std::initializer_list<unsigned> bytes) -> std::string {
  std::string result;
  for (auto byte : bytes) result.push_back(static_cast<char>(byte));
  return result;
}

TEST(UnknownMembers, MessagePackValidatesNonTextKeysAndOpaqueValues) {
  const auto prefix = Bytes({0x82, 0xa2, 'i', 'd', 1, 0xa1, 'x'});
  Invalid<msgpack::Reader<>>(
      prefix + Bytes({0x82, 0x91, 1, 0, 0x91, 0xcc, 1, 0}),
      ErrorCode::duplicate_member);
  Invalid<msgpack::Reader<>>(
      prefix + Bytes({0x82, 0x82, 1, 2, 3, 4, 0, 0x82, 3, 4, 1, 2, 1}),
      ErrorCode::duplicate_member);
  Invalid<msgpack::Reader<>>(prefix + Bytes({0x81, 0xa1, 0xff, 1}),
                             ErrorCode::invalid_utf8);
  Invalid<msgpack::Reader<>>(prefix + Bytes({0xd4, 0xff, 0}),
                             ErrorCode::invalid_length);
  Invalid<msgpack::Reader<2>>(prefix + Bytes({0x91, 0x90}),
                              ErrorCode::depth_limit_exceeded);
  const auto input = prefix + Bytes({0x81, 0x91, 1, 0xd4, 0x42, 0xff});
  Capture record;
  ASSERT_TRUE(decode_document_into<msgpack::Reader<>>(record, input).is_ok());
  std::string output;
  msgpack::Writer writer{output};
  ASSERT_TRUE(encode_into(record, writer));
  EXPECT_EQ(output, input);
}

auto Document(std::string elements) -> std::string {
  const auto size = elements.size() + 5;
  EXPECT_LT(size, 256u);
  return Bytes({static_cast<unsigned>(size), 0, 0, 0}) + elements + char(0);
}
TEST(UnknownMembers, BsonChecksKeysInsideOpaqueCodeWithScope) {
  const auto member = Bytes({0x0a, 'x', 0});
  const auto scope = Document(member + member);
  const auto bad_code =
      Bytes({static_cast<unsigned>(9 + scope.size()), 0, 0, 0, 1, 0, 0, 0, 0}) +
      scope;
  Invalid<bson::Reader<>>(Document(Bytes({0x0f, 'e', 0}) + bad_code),
                          ErrorCode::duplicate_member);
  Invalid<bson::Reader<>>(Document(Bytes({0x03, 'e', 0}) + scope),
                          ErrorCode::duplicate_member);
  Invalid<bson::Reader<>>(Document(Bytes({0x02, 'e', 0, 2, 0, 0, 0, 0xff, 0})),
                          ErrorCode::invalid_utf8);
  Invalid<bson::Reader<1>>(Document(Bytes({0x03, 'e', 0}) + Document("")),
                           ErrorCode::depth_limit_exceeded);
  const auto input = Document(
      Bytes({0x10, 'i', 'd', 0, 1, 0, 0, 0, 0x0b, 'r', 0, 'x', 0, 'i', 0}));
  Capture record;
  ASSERT_TRUE(decode_document_into<bson::Reader<>>(record, input).is_ok());
  std::string output;
  bson::Writer writer{output};
  ASSERT_TRUE(encode_into(record, writer));
  EXPECT_EQ(output, input);
}

TEST(UnknownMembers, TomlCapturesInterleavedTablesAndMultilineStrings) {
  Capture record;
  ASSERT_TRUE(
      decode_document_into<toml::Reader<>>(record,
                                           "id = 1\n[x]\ns = '''a\nb'''\n[y]\nn "
                                           "= 1\n[x.child]\nday = 1979-05-27\n")
          .is_ok());
  std::string output;
  toml::Writer writer{output};
  ASSERT_TRUE(encode_into(record, writer));
  EXPECT_EQ(output,
            "\"id\" = 1\n\"x\" = {\"s\" = \"a\\nb\", \"child\" = {\"day\" = "
            "1979-05-27}}\n\"y\" = {\"n\" = 1}\n");
  Invalid<toml::Reader<>>("id=1\nx={a=1,\"\\u0061\"=2}",
                          ErrorCode::duplicate_member);
  Invalid<toml::Reader<>>(std::string("id=1\nx=\"") + char(0xff) + "\"",
                          ErrorCode::invalid_utf8);
  Invalid<toml::Reader<2>>("id=1\nx=[[]]", ErrorCode::depth_limit_exceeded);
}
}  // namespace
