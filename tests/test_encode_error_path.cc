#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "hosq/bson/writer.hh"
#include "hosq/cbor/writer.hh"
#include "hosq/flexbuffers/writer.hh"
#include "hosq/hosq.hh"
#include "hosq/json/compact_writer.hh"
#include "hosq/json/dom.hh"
#include "hosq/msgpack/writer.hh"
#include "hosq/toml/writer.hh"
#include "hosq/yaml/writer.hh"

namespace {
using namespace hosq;
namespace t = hosq::types;
namespace v = t::value;
using P = PathSegment;

template <class W, class S>
auto failure(const S& schema) -> Error {
  std::string output;
  W writer(output);
  EXPECT_FALSE(encode_into(schema, writer));
  return writer.error();
}

template <class W>
class EncodePath : public testing::Test {};
using Writers = testing::Types<json::CompactWriter<>, bson::Writer<>,
                               msgpack::Writer<>, toml::Writer<>, cbor::Writer<>,
                               flexbuffers::Writer<>, yaml::Writer<>>;
TYPED_TEST_SUITE(EncodePath, Writers);

TYPED_TEST(EncodePath, NestedFieldsIndicesAndOwnedTextKeys) {
  struct Record {
    t::Try<t::Mapping<"groups", v::String, v::Array<v::String>>> groups;
  } record;
  auto& groups = (*record.groups).emplace();
  groups.emplace_back("first", std::vector<std::string>{});
  groups.emplace_back(
      "private\n\"key",
      std::vector<std::string>{"prefix secret", "value secret\xff"});
  const auto error = failure<TypeParam>(record);
  groups.clear();
  EXPECT_EQ(error.code, ErrorCode::invalid_utf8);
  EXPECT_EQ(error.path, (ErrorPath{P::field("groups"),
                                   P::key("private\n\"key", 1), P::element(1)}));
  EXPECT_EQ(format_encode_error(error),
            R"($["groups"][key 1][1]: invalid UTF-8)");
  EXPECT_EQ(format_encode_error(error, MappingKeyDisplay::name),
            R"($["groups"]["private\x0a\"key"][1]: invalid UTF-8)");
}

TYPED_TEST(EncodePath, InvalidAndDuplicateKeysUseTheFailingOrdinal) {
  v::Mapping<v::String, v::Int64> mapping;
  mapping->emplace_back("first", 10);
  mapping->emplace_back("secret\xff", 20);
  auto error = failure<TypeParam>(mapping);
  EXPECT_EQ(error.code, ErrorCode::invalid_utf8);
  EXPECT_EQ(error.path, (ErrorPath{P::key_at(1)}));
  mapping->entries()[1].first = "first";
  error = failure<TypeParam>(mapping);
  EXPECT_EQ(error.code, ErrorCode::duplicate_member);
  EXPECT_EQ(error.offset, 0u);  // Duplicate detection precedes the first write.
  EXPECT_EQ(error.path, (ErrorPath{P::key_at(1)}));
}

TYPED_TEST(EncodePath, DynamicEntriesTuplesAndStickyFirstFailure) {
  struct Pair {
    v::Bool first;
    v::Optional<v::String> second;
  };
  struct Record {
    t::Int64<"id"> id;
    Entry<v::String, Pair> entry;
  } record;
  record.entry.key() = "";
  std::string output;
  TypeParam writer(output);
  EXPECT_FALSE(Encoder<TypeParam>::encode_to_writer(record, writer));
  const auto original = writer.error();
  EXPECT_EQ(original.code, ErrorCode::invalid_object_state);
  EXPECT_EQ(original.path, (ErrorPath{P::key("", 1), P::element(1)}));
  EXPECT_FALSE(encode_into(record, writer));
  EXPECT_EQ(writer.error().path, original.path);
  EXPECT_EQ(writer.error().offset, original.offset);
  EXPECT_EQ(writer.error().detail, original.detail);
}

using Value = std::variant<int, std::optional<int>>;
TYPED_TEST(EncodePath, NativeContainersShareTheTypedTraversalLocations) {
  MappingValue<std::string, std::vector<Value>> paired;
  paired.emplace_back("name", std::vector<Value>{1, std::optional<int>{}});
  Map<std::vector<std::string>, std::vector<std::vector<Value>>> parallel;
  parallel.keys().emplace_back("name");
  parallel.values().push_back(paired.entries().front().second);
  auto check = [](const auto& storage) {
    std::string output;
    TypeParam writer(output);
    EXPECT_FALSE(ext::EncodeValue<TypeParam>{}(storage, writer));
    EXPECT_EQ(writer.error().path, (ErrorPath{P::key("name"), P::element(1)}));
  };
  check(paired);
  check(parallel);
}

struct MaskKey {
  auto operator()(std::string_view) const -> std::string_view {
    return "public";
  }
};
using MaskedKey = Elem<v::String::decoder_type{}, step<MaskKey> | encode::value>;
TYPED_TEST(EncodePath, CustomKeyEncoderDoesNotExposeItsInput) {
  v::Mapping<MaskedKey, v::Optional<v::String>> mapping;
  mapping->emplace_back("private source", std::nullopt);
  EXPECT_EQ(failure<TypeParam>(mapping).path, (ErrorPath{P::key_at(0)}));
}

TEST(EncodeErrorPath, MessagePackCompoundKeyLocatesItsFailedElement) {
  struct Pair {
    v::Int8 first;
    v::Optional<v::Int8> second;
  };
  struct Record {
    Entry<Pair, v::Int8> entry;
  } record;
  auto error = failure<msgpack::Writer<>>(record);
  EXPECT_EQ(error.path, (ErrorPath{P::key_at(0), P::element(1)}));
  record.entry.key().second.value() = 2;
  MappingValue<Pair, std::optional<int>> mapping;
  mapping.emplace_back(record.entry.key(), std::nullopt);
  std::string out;
  msgpack::Writer writer(out);
  EXPECT_FALSE(ext::EncodeValue<decltype(writer)>{}(mapping, writer));
  EXPECT_EQ(writer.error().path, (ErrorPath{P::key_at(0)}));
}

TEST(EncodeErrorPath, JsonDomReplayComposesWithSchemaTraversal) {
  using Dom = Elem<decode::json_dom<> | store::assign, encode::json_dom>;
  struct Wrapper {
    t::Field<"payload", Dom> payload;
  } wrapper;
  ASSERT_TRUE(
      wrapper.payload->assign(R"({"a":[0,{"secret":"unused"}]})").is_ok());
  auto error = failure<json::CompactWriter<3>>(wrapper);
  EXPECT_EQ(error.code, ErrorCode::depth_limit_exceeded);
  EXPECT_EQ(error.path,
            (ErrorPath{P::field("payload"), P::key("a"), P::element(1)}));
}

TEST(EncodeErrorPath, FormattingOmitsFreeFormDetailAndEscapesArbitraryBytes) {
  Error error{
      ErrorCode::write_failed,
      123,
      "secret\r\ndetail",
      {P::field(std::string_view{"x\\\0\x7f", 4}), P::key("\xff\xe2\x80\xa8")}};
  EXPECT_EQ(format_encode_error(error, MappingKeyDisplay::name),
            R"($["x\\\x00\x7f"]["\xff\xe2\x80\xa8"]: write failed)");
}

TEST(EncodeErrorPath, RootErrorsHaveNoSegmentsAndSuccessSkipsLocationFactory) {
  v::Optional<v::Int64> empty;
  EXPECT_TRUE(failure<json::CompactWriter<>>(empty).path.empty());
  std::string output;
  msgpack::Writer writer(output);
  int calls = 0;
  ASSERT_TRUE(encode_at(
      writer,
      [&] {
        ++calls;
        return P::element(0);
      },
      [&] { return writer.write_number(1); }));
  EXPECT_EQ(calls, 0);
  EXPECT_TRUE(writer.error().path.empty());
}
}  // namespace
