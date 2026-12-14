#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "hosq/format/bson/writer.hh"
#include "hosq/format/cbor/writer.hh"
#include "hosq/format/flexbuffers/writer.hh"
#include "hosq/format/json/reader.hh"
#include "hosq/format/json/writer.hh"
#include "hosq/format/msgpack/writer.hh"
#include "hosq/format/toml/writer.hh"
#include "hosq/format/yaml/writer.hh"
#include "hosq/hosq.hh"
#include "support/cursor_values.hh"

namespace {

using namespace hosq;
namespace t = hosq::types;
using P = PathSegment;

template <class W, class S>
auto failure(const S& schema) -> Error {
  std::string output;
  return dump<W>(schema, output);
}

template <class W>
class EncodePath : public testing::Test {};

using Writers = testing::Types<json::CompactWriter<>, bson::Writer<>,
                               msgpack::Writer<>, toml::Writer<>, cbor::Writer<>,
                               flexbuffers::Writer<>, yaml::Writer<>>;
TYPED_TEST_SUITE(EncodePath, Writers);

TYPED_TEST(EncodePath, DumpWritesTheSameDocumentFromSchemaDomAndView) {
  struct Record {
    Field<"name", cursor_test::Text> name;
  } record;

  *record.name = "Ada";
  Dom dom;
  ASSERT_FALSE(hosq::detail::parse_value<json::Reader<>>(
      dom, R"({"record":{"name":"Ada"}})"));

  const auto view = dom.view()["record"];
  std::string expected;
  TypeParam writer(expected);
  ASSERT_FALSE(dump(record, writer));
  ASSERT_FALSE(expected.empty());

  std::string typed, owned, subtree;
  ASSERT_FALSE(dump<TypeParam>(record, typed));
  ASSERT_FALSE(dump<TypeParam>(view.clone(), owned));
  ASSERT_FALSE(dump<TypeParam>(view, subtree));
  EXPECT_EQ(typed, expected);
  EXPECT_EQ(owned, expected);
  EXPECT_EQ(subtree, expected);
}

TYPED_TEST(EncodePath, NestedFieldsIndicesAndOwnedTextKeys) {
  struct Record {
    hosq::Field<"groups", t::Mapping<cursor_test::Text,
                                     cursor_test::List<cursor_test::Text>>>
        groups;
  } record;

  auto& groups = *record.groups;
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

TYPED_TEST(EncodePath, InvalidKeysUseTheFailingOrdinal) {
  t::Mapping<cursor_test::Text, t::Int64> mapping;
  mapping->emplace_back("first", 10);
  mapping->emplace_back("secret\xff", 20);
  auto error = failure<TypeParam>(mapping);
  EXPECT_EQ(error.code, ErrorCode::invalid_utf8);
  EXPECT_EQ(error.path, (ErrorPath{P::key_at(1)}));
}

TEST(EncodePath, TomlStillRejectsRepeatedMappingKeys) {
  t::Mapping<cursor_test::Text, t::Int64> mapping;
  mapping->emplace_back("first", 10);
  mapping->emplace_back("first", 20);
  const auto error = failure<toml::Writer<>>(mapping);
  EXPECT_EQ(error.code, ErrorCode::duplicate_member);
  EXPECT_EQ(error.path, (ErrorPath{P::key_at(1)}));
}

TYPED_TEST(EncodePath, DynamicEntriesTuplesAndStickyFirstFailure) {
  struct Pair {
    t::Bool first;
    Elem<decode::optional<cursor_test::Text> | store::assign, encode::value>
        second;
  };

  struct Record {
    hosq::Field<"id", t::Int64> id;
    Entry<cursor_test::Text, Pair> entry;
  } record;

  record.entry.key() = "";
  std::string output;
  TypeParam writer(output);
  EXPECT_FALSE(
      hosq::detail::Encoder<TypeParam>::encode_to_writer(record, writer));
  const auto original = writer.error();
  EXPECT_EQ(original.code, ErrorCode::invalid_object_state);
  EXPECT_EQ(original.path, (ErrorPath{P::key("", 1), P::element(1)}));
  const auto error = dump(record, writer);
  EXPECT_EQ(error.code, original.code);
  EXPECT_EQ(error.path, original.path);
  EXPECT_EQ(error.offset, original.offset);
  EXPECT_EQ(error.detail, original.detail);
}

using Value = std::variant<int, std::optional<int>>;

TYPED_TEST(EncodePath, NativeContainersShareTheTypedTraversalLocations) {
  MappingValue<std::string, std::vector<Value>> paired;
  paired.emplace_back("name", std::vector<Value>{1, std::optional<int>{}});
  Map<std::vector<std::string>, std::vector<std::vector<Value>>> parallel;
  parallel.keys().emplace_back("name");
  parallel.values().push_back(paired.entries().front().second);
  auto check = [](const auto& storage) -> auto {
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

using MaskedKey =
    Elem<cursor_test::Text::decoder_type{}, step<MaskKey> | encode::value>;

TYPED_TEST(EncodePath, CustomKeyEncoderDoesNotExposeItsInput) {
  t::Mapping<MaskedKey, Elem<decode::optional<cursor_test::Text> | store::assign,
                             encode::value>>
      mapping;
  mapping->emplace_back("private source", std::nullopt);
  EXPECT_EQ(failure<TypeParam>(mapping).path, (ErrorPath{P::key_at(0)}));
}

TEST(EncodeErrorPath, MessagePackCompoundKeyLocatesItsFailedElement) {
  struct Pair {
    t::Int8 first;
    Elem<decode::optional<t::Int8> | store::assign, encode::value> second;
  };

  struct Record {
    Entry<Pair, t::Int8> entry;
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

TEST(EncodeErrorPath, DomReplayComposesWithSchemaTraversal) {
  using DomElem = Elem<decode::dom | store::assign, encode::dom>;

  struct Wrapper {
    hosq::Entry<hosq::Key<"payload">, DomElem> payload;
  } wrapper;

  DomElem captured;
  ASSERT_TRUE(hosq::detail::decode_into<json::FastReader<>>(
                  captured, R"({"a":[0,{"secret":"unused"}]})")
                  .is_ok());
  *wrapper.payload = std::move(captured.value());
  auto error = failure<json::CompactWriter<3>>(wrapper);
  EXPECT_EQ(error.code, ErrorCode::depth_limit_exceeded);
  EXPECT_EQ(error.path,
            (ErrorPath{P::field("payload"), P::key("a"), P::element(1)}));
}

TEST(EncodeErrorPath, FormattingOmitsFreeFormDetailAndEscapesArbitraryBytes) {
  Error error{.code = ErrorCode::write_failed,
              .offset = 123,
              .detail = "secret\r\ndetail",
              .path = {P::field(std::string_view{"x\\\0\x7f", 4}),
                       P::key("\xff\xe2\x80\xa8")}};
  EXPECT_EQ(format_encode_error(error, MappingKeyDisplay::name),
            R"($["x\\\x00\x7f"]["\xff\xe2\x80\xa8"]: write failed)");
}

TEST(EncodeErrorPath, RootErrorsHaveNoSegmentsAndSuccessSkipsLocationFactory) {
  Elem<decode::optional<t::Int64> | store::assign, encode::value> empty;
  EXPECT_TRUE(failure<json::CompactWriter<>>(empty).path.empty());
  std::string output;
  msgpack::Writer writer(output);
  int calls = 0;
  ASSERT_TRUE(encode_at(
      writer,
      [&]() -> auto {
        ++calls;
        return P::element(0);
      },
      [&]() -> auto { return writer.write_number(1); }));
  EXPECT_EQ(calls, 0);
  EXPECT_TRUE(writer.error().path.empty());
}

}  // namespace
