#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <string>
#include <variant>
#include <vector>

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
#include "hosq/hosq.hh"
#include "support/cursor_values.hh"

namespace {

using namespace hosq;
namespace t = hosq::types;

template <class RollbackArg>
struct CheckpointState {
  [[nodiscard]] auto checkpoint() const -> int;
  void rollback(RollbackArg);
};

static_assert(ReaderStateConcept<CheckpointState<int>>);
static_assert(ReaderStateConcept<CheckpointState<const int&>>);
static_assert(!ReaderStateConcept<CheckpointState<int&&>>);

using Id = t::Variant<cursor_test::Text, t::Int64>;
static_assert(
    std::same_as<Id::storage_type, std::variant<std::string, std::int64_t>>);

struct Request {
  hosq::Field<"audience", t::Variant<cursor_test::List<cursor_test::Text>,
                                     cursor_test::Text>>
      audience;
};

struct TextMsg {
  hosq::Field<"text", cursor_test::Text> text;
};

struct NumMsg {
  hosq::Field<"num", t::Int64> num;
};

struct Envelope {
  hosq::Field<"payload", t::Variant<TextMsg, NumMsg>> payload;
};

template <class Reader, class Writer, class Schema>
auto roundtrip(const Schema& src, Schema& dst) -> Error {
  std::string wire;
  if (auto error = hosq::dump<Writer>(src, wire)) return error;
  return hosq::detail::parse_value<Reader>(dst, wire);
}

template <StringLiteral Tag>
using TagValue =
    Elem<scan::scalar | decode::string_source | construct<std::string> |
             decode::detail::json_unescape | validate::match<Tag> |
             store::assign,
         encode::value>;

template <StringLiteral Tag>
struct Message {
  Field<"type", TagValue<Tag>> type;
  Field<"value", t::Int64> value;
};

TEST(Variant, SelectsStructByTagValue) {
  auto check = []<class Reader>() -> void {
    using Value = t::Variant<Message<"name">, Message<"id">>;
    Value name;
    ASSERT_FALSE(
        hosq::detail::parse_value<Reader>(name, R"({"type":"name","value":7})"));
    EXPECT_EQ(*std::get<0>(*name).value, 7);
    Value id;
    ASSERT_FALSE(
        hosq::detail::parse_value<Reader>(id, R"({"value":8,"type":"id"})"));
    EXPECT_EQ(*std::get<1>(*id).value, 8);
    Value unknown;
    EXPECT_EQ(hosq::detail::parse_value<Reader>(unknown,
                                                R"({"type":"other","value":9})")
                  .code,
              ErrorCode::candidate_rejected);
  };
  check.template operator()<json::SimpleReader>();
  check.template operator()<json::FastReader<>>();
}

TEST(Variant, ScalarVariantWorksWithoutManualPredicates) {
  cursor_test::List<Id> ids;
  const auto err = hosq::detail::parse_value<json::FastReader<>>(
      ids, R"(["007", 9007199254740993, "008", -42])");
  ASSERT_FALSE(err) << err.detail;
  ASSERT_EQ(ids->size(), 4U);
  EXPECT_EQ(std::get<0>(ids->at(0)), "007");
  EXPECT_EQ(std::get<1>(ids->at(1)), 9007199254740993LL);
  EXPECT_EQ(std::get<0>(ids->at(2)), "008");
  EXPECT_EQ(std::get<1>(ids->at(3)), -42LL);

  // Also verify with SimpleReader.
  cursor_test::List<Id> ids_simple;
  ASSERT_FALSE(hosq::detail::parse_value<json::SimpleReader>(
      ids_simple, R"(["007", 9007199254740993, "008", -42])"));
  EXPECT_EQ(ids_simple.value(), ids.value());

  std::string encoded;
  ASSERT_FALSE(hosq::dump<json::CompactWriter<>>(ids, encoded));
  EXPECT_EQ(encoded, R"(["007",9007199254740993,"008",-42])");
}

TEST(Variant, NamedFieldAudienceArrayOrStringAcrossAllFormats) {
  Request array_req;
  *array_req.audience = std::vector<std::string>{"client", "service"};

  Request string_req;
  *string_req.audience = std::string("single-service");

  auto check_codec = [&]<class R, class W>() -> auto {
    Request dst_arr;
    ASSERT_FALSE((roundtrip<R, W>(array_req, dst_arr)));
    ASSERT_EQ(dst_arr.audience->index(), 0U);
    EXPECT_EQ(std::get<0>((*dst_arr.audience)),
              (std::vector<std::string>{"client", "service"}));

    Request dst_str;
    ASSERT_FALSE((roundtrip<R, W>(string_req, dst_str)));
    ASSERT_EQ(dst_str.audience->index(), 1U);
    EXPECT_EQ(std::get<1>((*dst_str.audience)), "single-service");
  };

  check_codec.template operator()<json::FastReader<>, json::CompactWriter<>>();
  check_codec.template operator()<toml::Reader<>, toml::Writer<>>();
  check_codec.template operator()<yaml::Reader<>, yaml::Writer<>>();
  check_codec.template operator()<cbor::Reader<>, cbor::Writer<>>();
  check_codec.template operator()<msgpack::Reader<>, msgpack::Writer<>>();
  check_codec.template operator()<bson::Reader<>, bson::Writer<>>();
  check_codec
      .template operator()<flexbuffers::Reader<>, flexbuffers::Writer<>>();
}

TEST(Variant, AggregateStructCandidatesAcrossAllFormats) {
  Envelope text_env;
  TextMsg tm;
  *tm.text = "hello";
  *text_env.payload = tm;

  Envelope num_env;
  NumMsg nm;
  *nm.num = 12345;
  *num_env.payload = nm;

  auto check_codec = [&]<class R, class W>() -> auto {
    Envelope dst_t;
    ASSERT_FALSE((roundtrip<R, W>(text_env, dst_t)));
    ASSERT_EQ(dst_t.payload->index(), 0U);
    EXPECT_EQ(*std::get<0>((*dst_t.payload)).text, "hello");

    Envelope dst_n;
    ASSERT_FALSE((roundtrip<R, W>(num_env, dst_n)));
    ASSERT_EQ(dst_n.payload->index(), 1U);
    EXPECT_EQ(*std::get<1>((*dst_n.payload)).num, 12345);
  };

  check_codec.template operator()<json::FastReader<>, json::CompactWriter<>>();
  check_codec.template operator()<toml::Reader<>, toml::Writer<>>();
  check_codec.template operator()<yaml::Reader<>, yaml::Writer<>>();
  check_codec.template operator()<cbor::Reader<>, cbor::Writer<>>();
  check_codec.template operator()<msgpack::Reader<>, msgpack::Writer<>>();
  check_codec.template operator()<bson::Reader<>, bson::Writer<>>();
  check_codec
      .template operator()<flexbuffers::Reader<>, flexbuffers::Writer<>>();
}

TEST(Variant, NullableAndWideIntegerFallbackAndOptionalAlias) {
  using NullableInt = t::Variant<t::Null, t::Int64>;
  NullableInt n1;
  ASSERT_FALSE(hosq::detail::parse_value<json::FastReader<>>(n1, "null"));
  EXPECT_EQ(n1->index(), 0U);

  NullableInt n2;
  ASSERT_FALSE(hosq::detail::parse_value<json::FastReader<>>(n2, "-7"));
  ASSERT_EQ(n2->index(), 1U);
  EXPECT_EQ(std::get<1>(*n2), -7);

  using WideInt = t::Variant<t::Int64, t::Uint64>;
  WideInt w;
  ASSERT_FALSE(
      hosq::detail::parse_value<json::FastReader<>>(w, "18446744073709551615"));
  ASSERT_EQ(w->index(), 1U);
  EXPECT_EQ(std::get<1>(*w), std::numeric_limits<std::uint64_t>::max());

  struct OptAliased {
    hosq::Optional<"val", Id, t::alias<"v">> val;
  };

  OptAliased a;
  ASSERT_FALSE(
      hosq::detail::parse_value<json::FastReader<>>(a, R"({"v":"ok"})"));
  const auto& selected = *a.val;
  if (!selected) FAIL() << "expected a selected variant";
  EXPECT_EQ(std::get<0>(*selected), "ok");

  OptAliased empty;
  ASSERT_FALSE(hosq::detail::parse_value<json::FastReader<>>(empty, "{}"));
  EXPECT_FALSE(empty.val.has_value());
}

TEST(Variant, ReportsCandidateRejectedAndEncodeErrorPath) {
  Request req;
  const auto err =
      hosq::detail::parse_value<json::FastReader<>>(req, R"({"audience": 123})");
  EXPECT_EQ(err.code, ErrorCode::candidate_rejected);

  // Syntax errors inside a candidate preserve the deepest syntax error & offset
  // instead of collapsing to candidate_rejected at offset 0.
  using ArrVariant = t::Variant<cursor_test::List<cursor_test::Text>,
                                cursor_test::List<t::Int64>>;
  ArrVariant fast_arr;
  const auto fast_syn =
      hosq::detail::parse_value<json::FastReader<>>(fast_arr, "[1,2,]");
  EXPECT_EQ(fast_syn.code, ErrorCode::unexpected_token);
  EXPECT_EQ(fast_syn.offset, 5U);

  ArrVariant simple_arr;
  const auto simple_syn =
      hosq::detail::parse_value<json::SimpleReader>(simple_arr, "[1,2,]");
  EXPECT_EQ(simple_syn.code, ErrorCode::unexpected_token);
  EXPECT_EQ(simple_syn.offset, 5U);

  Request bad;
  *bad.audience = std::vector<std::string>{"ok", "bad\xff"};
  std::string out;
  const auto writer_error = hosq::dump<json::CompactWriter<>>(bad, out);
  ASSERT_TRUE(writer_error);
  EXPECT_EQ(writer_error.code, ErrorCode::invalid_utf8);
  EXPECT_EQ(format_encode_error(writer_error),
            R"($["audience"][1]: invalid UTF-8)");
}

}  // namespace
