#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <string>
#include <variant>
#include <vector>

#include "hosq/bson/reader.hh"
#include "hosq/bson/writer.hh"
#include "hosq/cbor/reader.hh"
#include "hosq/cbor/writer.hh"
#include "hosq/flexbuffers/reader.hh"
#include "hosq/flexbuffers/writer.hh"
#include "hosq/hosq.hh"
#include "hosq/json/compact_writer.hh"
#include "hosq/json/fast_reader.hh"
#include "hosq/json/simple_reader.hh"
#include "hosq/msgpack/reader.hh"
#include "hosq/msgpack/writer.hh"
#include "hosq/toml/reader.hh"
#include "hosq/toml/writer.hh"
#include "hosq/yaml/reader.hh"
#include "hosq/yaml/writer.hh"

namespace {
using namespace hosq;
namespace t = hosq::types;
namespace v = t::value;

using Id = v::Variant<v::String, v::Int64>;
static_assert(
    std::same_as<Id::storage_type, std::variant<std::string, std::int64_t>>);

struct Request {
  t::Variant<"audience", v::Array<v::String>, v::String> audience;
};

struct TextMsg {
  t::String<"text"> text;
};

struct NumMsg {
  t::Int64<"num"> num;
};

struct Envelope {
  t::Variant<"payload", TextMsg, NumMsg> payload;
};

template <class Reader, class Writer, class Schema>
auto roundtrip(const Schema& src, Schema& dst) -> Error {
  std::string wire;
  Writer writer(wire);
  if (!encode_into(src, writer)) return writer.error();
  return parse<Reader>(dst, wire);
}

TEST(Variant, ScalarVariantWorksWithoutManualPredicates) {
  v::Array<Id> ids;
  const auto err =
      parse<json::FastReader<>>(ids, R"(["007", 9007199254740993, "008", -42])");
  ASSERT_FALSE(err) << err.detail;
  ASSERT_EQ(ids->size(), 4U);
  EXPECT_EQ(std::get<0>(ids->at(0)), "007");
  EXPECT_EQ(std::get<1>(ids->at(1)), 9007199254740993LL);
  EXPECT_EQ(std::get<0>(ids->at(2)), "008");
  EXPECT_EQ(std::get<1>(ids->at(3)), -42LL);

  // Also verify with SimpleReader.
  v::Array<Id> ids_simple;
  ASSERT_FALSE(parse<json::SimpleReader>(
      ids_simple, R"(["007", 9007199254740993, "008", -42])"));
  EXPECT_EQ(ids_simple.value(), ids.value());

  std::string encoded;
  json::CompactWriter<> writer(encoded);
  ASSERT_TRUE(encode_into(ids, writer));
  EXPECT_EQ(encoded, R"(["007",9007199254740993,"008",-42])");
}

TEST(Variant, NamedFieldAudienceArrayOrStringAcrossAllFormats) {
  Request array_req;
  *array_req.audience = std::vector<std::string>{"client", "service"};

  Request string_req;
  *string_req.audience = std::string("single-service");

  auto check_codec = [&]<class R, class W>() {
    Request dst_arr;
    ASSERT_FALSE((roundtrip<R, W>(array_req, dst_arr)));
    ASSERT_EQ(dst_arr.audience->value().index(), 0U);
    EXPECT_EQ(std::get<0>(dst_arr.audience->value()),
              (std::vector<std::string>{"client", "service"}));

    Request dst_str;
    ASSERT_FALSE((roundtrip<R, W>(string_req, dst_str)));
    ASSERT_EQ(dst_str.audience->value().index(), 1U);
    EXPECT_EQ(std::get<1>(dst_str.audience->value()), "single-service");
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

  auto check_codec = [&]<class R, class W>() {
    Envelope dst_t;
    ASSERT_FALSE((roundtrip<R, W>(text_env, dst_t)));
    ASSERT_EQ(dst_t.payload->value().index(), 0U);
    EXPECT_EQ(*std::get<0>(dst_t.payload->value()).text, "hello");

    Envelope dst_n;
    ASSERT_FALSE((roundtrip<R, W>(num_env, dst_n)));
    ASSERT_EQ(dst_n.payload->value().index(), 1U);
    EXPECT_EQ(*std::get<1>(dst_n.payload->value()).num, 12345);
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
  using NullableInt = v::Variant<v::Null, v::Int64>;
  NullableInt n1;
  ASSERT_FALSE(parse<json::FastReader<>>(n1, "null"));
  EXPECT_EQ(n1->index(), 0U);

  NullableInt n2;
  ASSERT_FALSE(parse<json::FastReader<>>(n2, "-7"));
  ASSERT_EQ(n2->index(), 1U);
  EXPECT_EQ(std::get<1>(*n2), -7);

  using WideInt = v::Variant<v::Int64, v::Uint64>;
  WideInt w;
  ASSERT_FALSE(parse<json::FastReader<>>(w, "18446744073709551615"));
  ASSERT_EQ(w->index(), 1U);
  EXPECT_EQ(std::get<1>(*w), std::numeric_limits<std::uint64_t>::max());

  struct OptAliased {
    t::Optional<"val", Id, t::alias<"v">> val;
  };
  OptAliased a;
  ASSERT_FALSE(parse<json::FastReader<>>(a, R"({"v":"ok"})"));
  ASSERT_TRUE(a.val->has_value());
  EXPECT_EQ(std::get<0>(a.val->value()), "ok");

  OptAliased empty;
  ASSERT_FALSE(parse<json::FastReader<>>(empty, "{}"));
  EXPECT_FALSE(empty.val->has_value());
}

TEST(Variant, ReportsCandidateRejectedAndEncodeErrorPath) {
  Request req;
  const auto err = parse<json::FastReader<>>(req, R"({"audience": 123})");
  EXPECT_EQ(err.code, ErrorCode::candidate_rejected);

  // Syntax errors inside a candidate preserve the deepest syntax error & offset
  // instead of collapsing to candidate_rejected at offset 0.
  using ArrVariant = v::Variant<v::Array<v::String>, v::Array<v::Int64>>;
  ArrVariant fast_arr;
  const auto fast_syn = parse<json::FastReader<>>(fast_arr, "[1,2,]");
  EXPECT_EQ(fast_syn.code, ErrorCode::unexpected_token);
  EXPECT_EQ(fast_syn.offset, 5U);

  ArrVariant simple_arr;
  const auto simple_syn = parse<json::SimpleReader>(simple_arr, "[1,2,]");
  EXPECT_EQ(simple_syn.code, ErrorCode::unexpected_token);
  EXPECT_EQ(simple_syn.offset, 5U);

  Request bad;
  *bad.audience = std::vector<std::string>{"ok", "bad\xff"};
  std::string out;
  json::CompactWriter<> writer(out);
  ASSERT_FALSE(encode_into(bad, writer));
  EXPECT_EQ(writer.error().code, ErrorCode::invalid_utf8);
  EXPECT_EQ(format_encode_error(writer.error()),
            R"($["audience"][1]: invalid UTF-8)");
}
}  // namespace
