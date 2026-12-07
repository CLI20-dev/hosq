#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "hosq/decoder.hh"
#include "hosq/dom.hh"
#include "hosq/element.hh"
#include "hosq/encoder.hh"
#include "hosq/entry.hh"
#include "hosq/error.hh"
#include "hosq/extended_value_types.hh"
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
#include "hosq/pipeline.hh"
#include "hosq/pipeline/dom.hh"
#include "hosq/pipeline/encode.hh"
#include "hosq/pipeline/scan.hh"
#include "hosq/pipeline/store.hh"
#include "hosq/types.hh"

namespace {

using namespace hosq;
using enum DomKind;

struct ExtractTitleFn {
  auto operator()(const Dom& dom) const -> std::string {
    if (const auto sv = dom["title"].as<String>()) return std::string(*sv);
    return {};
  }
};

inline constexpr auto extract_title = step<ExtractTitleFn>;

struct TypedPayload {
  Entry<Key<"id">, types::Int64> id;
  Entry<Key<"name">, types::String> name;
  Entry<Key<"tags">, types::Array<types::String>> tags;
};

struct EnvelopeWithObjectDom {
  Entry<Key<"kind">, types::String> kind;
  Entry<Key<"payload">,
        Elem<scan::object | decode::dom | store::once, encode::dom>>
      payload;
};

struct EnvelopeWithTransform {
  Entry<Key<"meta">,
        Elem<scan::object | decode::dom | extract_title | store::once,
             encode::value>>
      title;
};

struct EnvelopeWithArrayDom {
  Entry<Key<"items">, Elem<scan::array | decode::dom | store::once, encode::dom>>
      items;
};

struct EnvelopeWithScalarDom {
  Entry<Key<"value">,
        Elem<scan::scalar | decode::dom | store::once, encode::dom>>
      value;
};

TEST(GenericDom, ScanObjectDecodeDomAndDownstreamDecode) {
  constexpr std::string_view input =
      R"({"kind":"user","payload":{"id":42,"name":"alice","tags":["a","b"]}})";

  EnvelopeWithObjectDom env;
  const auto err = decode_into<json::FastReader<>>(env, input);
  ASSERT_FALSE(err) << err.detail;
  EXPECT_EQ(*env.kind, "user");
  ASSERT_TRUE((*env.payload).is<Object>());
  EXPECT_EQ((*env.payload).size(), 3u);

  const auto id = (*env.payload).at("id");
  ASSERT_TRUE(id.has_value());
  EXPECT_EQ(id->as<Int64>(), 42);
  EXPECT_EQ(id->as<int>(), 42);

  // Downstream typed decode from captured hosq::Dom via DomReader.
  TypedPayload typed;
  const auto dom_err = decode_into<DomReader>(typed, *env.payload);
  ASSERT_FALSE(dom_err) << dom_err.detail;
  EXPECT_EQ(*typed.id, 42);
  EXPECT_EQ(*typed.name, "alice");
  ASSERT_EQ((*typed.tags).size(), 2u);
  EXPECT_EQ((*typed.tags)[0], "a");
  EXPECT_EQ((*typed.tags)[1], "b");
}

TEST(GenericDom, ScanObjectDecodeDomFeedsDownstreamPipelineStep) {
  constexpr std::string_view input = R"({"meta":{"title":"hello","n":1}})";
  EnvelopeWithTransform env;
  const auto err = decode_into<json::FastReader<>>(env, input);
  ASSERT_FALSE(err) << err.detail;
  EXPECT_EQ(*env.title, "hello");
}

TEST(GenericDom, ScanTypeChecksRejectMismatchedKinds) {
  {
    EnvelopeWithObjectDom env;
    const auto err =
        decode_into<json::FastReader<>>(env, R"({"kind":"x","payload":[1,2]})");
    EXPECT_EQ(err.code, ErrorCode::type_mismatch);
  }
  {
    EnvelopeWithArrayDom env;
    const auto err =
        decode_into<json::FastReader<>>(env, R"({"items":{"a":1}})");
    EXPECT_EQ(err.code, ErrorCode::type_mismatch);
  }
  {
    EnvelopeWithScalarDom env;
    const auto err = decode_into<json::FastReader<>>(env, R"({"value":[1]})");
    EXPECT_EQ(err.code, ErrorCode::type_mismatch);
  }
}

TEST(GenericDom, ScanArrayAndScalarCapture) {
  {
    EnvelopeWithArrayDom env;
    const auto err = decode_into<json::SimpleReader>(
        env, R"({"items":[1,true,"hi",null,3.5]})");
    ASSERT_FALSE(err) << err.detail;
    const auto& arr = *env.items;
    ASSERT_TRUE(arr.is<Array>());
    ASSERT_EQ(arr.size(), 5u);

    EXPECT_TRUE(arr[0].is<Int64>());
    EXPECT_TRUE((arr[0].is<Int64, Uint64, Double>()));
    EXPECT_EQ(arr[0].as<Int64>(), 1);

    EXPECT_TRUE(arr[1].is<Bool>());
    EXPECT_TRUE(arr[1].is<bool>());
    EXPECT_EQ(arr[1].as<Bool>(), true);

    EXPECT_TRUE(arr[2].is<String>());
    EXPECT_EQ(arr[2].as<String>(), "hi");

    EXPECT_TRUE(arr[3].is<Null>());
    EXPECT_TRUE(arr[3].is<std::nullptr_t>());
    EXPECT_EQ(arr[3].as<Null>(), nullptr);

    EXPECT_TRUE(arr[4].is<Double>());
    EXPECT_TRUE(arr[4].is<float>());
    const auto d = arr[4].as<Double>();
    ASSERT_TRUE(d.has_value());
    EXPECT_DOUBLE_EQ(*d, 3.5);
    const auto f = arr[4].as<float>();
    ASSERT_TRUE(f.has_value());
    EXPECT_FLOAT_EQ(*f, 3.5f);
  }
  {
    EnvelopeWithScalarDom env;
    const auto err =
        decode_into<json::FastReader<>>(env, R"({"value":"line1\nline2"})");
    ASSERT_FALSE(err) << err.detail;
    EXPECT_EQ((*env.value).as<String>(), "line1\nline2");
  }
}

template <class Writer, class Reader>
void expect_cross_format_roundtrip(const Dom& original) {
  Elem<decode::dom | store::assign, encode::dom> out_elem;
  out_elem.value() = original;

  std::string encoded;
  Writer writer(encoded);
  Encoder<Writer> enc(writer);
  ASSERT_TRUE(enc.encode(out_elem)) << writer.error().detail;

  Elem<decode::dom | store::assign, encode::value> in_elem;
  const auto dec_err = decode_into<Reader>(in_elem, std::string_view(encoded));
  ASSERT_FALSE(dec_err) << dec_err.detail;
  EXPECT_EQ(in_elem.value(), original);
}

TEST(GenericDom, CrossFormatRoundTripAcrossAllSevenFormats) {
  constexpr std::string_view json_input =
      R"({"flag":true,"neg":-7,"pos":42,"real":2.5,"text":"hello\nworld","nums":[1,2,3],"nested":{"ok":false}})";

  Elem<decode::dom | store::assign, encode::value> root;
  const auto err = decode_into<json::FastReader<>>(root, json_input);
  ASSERT_FALSE(err) << err.detail;
  ASSERT_TRUE(root.value().is<Object>());

  expect_cross_format_roundtrip<json::Writer<>, json::FastReader<>>(
      root.value());
  expect_cross_format_roundtrip<cbor::Writer<>, cbor::Reader<>>(root.value());
  expect_cross_format_roundtrip<msgpack::Writer<>, msgpack::Reader<>>(
      root.value());
  expect_cross_format_roundtrip<bson::Writer<>, bson::Reader<>>(root.value());
  expect_cross_format_roundtrip<flexbuffers::Writer<>, flexbuffers::Reader<>>(
      root.value());
  expect_cross_format_roundtrip<toml::Writer<>, toml::Reader<>>(root.value());
  expect_cross_format_roundtrip<yaml::Writer<>, yaml::Reader<>>(root.value());
}

TEST(GenericDom, PreservesExtendedTypesAndBinary) {
  // MessagePack binary + instant + extension.
  {
    struct MsgPackDoc {
      Entry<Key<"bin">, types::Bytes> bin;
      Entry<Key<"ts">, types::Instant> ts;
      Entry<Key<"ext">, types::Extension> ext;
    };

    MsgPackDoc src;
    (*src.bin).value = {std::byte{0xde}, std::byte{0xad}};
    *src.ts = InstantValue{.seconds = 1700000000, .nanoseconds = 123456};
    *src.ext = ExtensionValue{.type = 7, .payload = {std::byte{0x42}}};

    std::string wire;
    msgpack::Writer<> writer(wire);
    Encoder<msgpack::Writer<>> enc(writer);
    ASSERT_TRUE(enc.encode(src)) << writer.error().detail;

    Elem<decode::dom | store::assign, encode::dom> dom_elem;
    ASSERT_FALSE(
        decode_into<msgpack::Reader<>>(dom_elem, std::string_view(wire)));

    const auto& d = dom_elem.value();
    ASSERT_TRUE(d.is<Object>());
    EXPECT_EQ(d["bin"].as<Binary>(), *src.bin);
    EXPECT_EQ(d["ts"].as<Instant>(), *src.ts);
    EXPECT_EQ(d["ext"].as<Extension>(), *src.ext);

    // Replay back to typed MsgPackDoc via DomReader.
    MsgPackDoc dst;
    ASSERT_FALSE(decode_into<DomReader>(dst, d));
    EXPECT_EQ(*dst.bin, *src.bin);
    EXPECT_EQ(*dst.ts, *src.ts);
    EXPECT_EQ(*dst.ext, *src.ext);
  }

  // TOML local date/time/datetime/offset datetime.
  {
    constexpr std::string_view toml_input =
        "d = 2026-12-07\n"
        "t = 12:34:56\n"
        "dt = 2026-12-07T12:34:56\n"
        "odt = 2026-12-07T12:34:56+09:00\n";
    Elem<decode::dom | store::assign, encode::dom> dom_elem;
    const auto err = decode_into<toml::Reader<>>(dom_elem, toml_input);
    ASSERT_FALSE(err) << err.detail;
    const auto& d = dom_elem.value();
    EXPECT_TRUE(d["d"].is<LocalDate>());
    EXPECT_TRUE(d["t"].is<LocalTime>());
    EXPECT_TRUE(d["dt"].is<LocalDateTime>());
    EXPECT_TRUE(d["odt"].is<OffsetDateTime>());

    std::string reencoded;
    toml::Writer<> writer(reencoded);
    Encoder<toml::Writer<>> enc(writer);
    ASSERT_TRUE(enc.encode(dom_elem)) << writer.error().detail;

    Elem<decode::dom | store::assign, encode::dom> dom_elem2;
    ASSERT_FALSE(
        decode_into<toml::Reader<>>(dom_elem2, std::string_view(reencoded)));
    EXPECT_EQ(dom_elem2.value(), d);
  }
}

TEST(GenericDom, DepthLimitAndEmptyDomErrors) {
  {
    Elem<decode::dom_with_depth<2> | store::assign, encode::dom> elem;
    const auto err = decode_into<json::FastReader<>>(elem, R"([[[1]]])");
    EXPECT_EQ(err.code, ErrorCode::depth_limit_exceeded);
  }
  {
    Elem<decode::dom | store::assign, encode::dom> elem;
    std::string out;
    json::Writer<> writer(out);
    Encoder<json::Writer<>> enc(writer);
    EXPECT_FALSE(enc.encode(elem));
    EXPECT_EQ(writer.error().code, ErrorCode::invalid_state);
  }
}

TEST(GenericDom, OperatorBracketChainingAndMissingLookups) {
  constexpr std::string_view input =
      R"({"users":[{"id":1,"name":"alice","tags":["dev"]},{"id":2,"name":"bob","tags":["qa","ops"]}],"nil":null})";

  Elem<decode::dom | store::assign, encode::dom> root;
  ASSERT_FALSE(decode_into<json::FastReader<>>(root, input));
  const Dom& dom = root.value();

  EXPECT_EQ(dom["users"][0]["name"].as<String>(), "alice");
  EXPECT_EQ(dom["users"][1]["id"].as<Int64>(), 2);
  EXPECT_EQ(dom["users"][1]["tags"][1].as<std::string_view>(), "ops");

  // Null value is present (not empty), whereas missing lookups are empty.
  const DomView nil = dom["nil"];
  EXPECT_TRUE(static_cast<bool>(nil));
  EXPECT_TRUE(nil.is<Null>());

  const DomView missing = dom["missing"][0]["deep"];
  EXPECT_FALSE(static_cast<bool>(missing));
  EXPECT_TRUE(missing.empty());
  EXPECT_FALSE(missing.is<Null>());
  EXPECT_EQ(missing.as<Int64>(), std::nullopt);

  EXPECT_TRUE(dom["users"][-1].empty());
  EXPECT_TRUE(dom["users"][99].empty());
  EXPECT_TRUE(dom["users"]["not_an_object"].empty());
  EXPECT_TRUE(dom[0].empty());
}

TEST(GenericDom, ArrayViewAndObjectViewIterationAndPositionalAccess) {
  static_assert(std::forward_iterator<DomArrayView::Iterator>);
  static_assert(std::forward_iterator<DomObjectView::Iterator>);

  constexpr std::string_view input =
      R"({"arr":[10,20,30],"empty_arr":[],"obj":{"first":1,"second":"two","third":[true,false]},"empty_obj":{}})";

  Elem<decode::dom | store::assign, encode::dom> root;
  ASSERT_FALSE(decode_into<json::FastReader<>>(root, input));
  const DomView v = root.value();

  const auto arr = v["arr"].as<Array>();
  ASSERT_TRUE(arr.has_value());
  EXPECT_EQ(arr->size(), 3u);
  EXPECT_FALSE(arr->empty());
  EXPECT_EQ((*arr)[0].as<Int64>(), 10);
  EXPECT_EQ((*arr)[2].as<Int64>(), 30);
  EXPECT_TRUE((*arr)[-1].empty());
  EXPECT_TRUE((*arr)[3].empty());

  std::vector<std::int64_t> collected;
  for (const DomView elem : *arr) {
    ASSERT_TRUE(elem.is<Int64>());
    collected.push_back(*elem.as<Int64>());
  }
  EXPECT_EQ(collected, (std::vector<std::int64_t>{10, 20, 30}));

  const auto empty_arr = v["empty_arr"].as<Array>();
  ASSERT_TRUE(empty_arr.has_value());
  EXPECT_TRUE(empty_arr->empty());
  EXPECT_EQ(empty_arr->begin(), empty_arr->end());

  const auto obj = v["obj"].as<Object>();
  ASSERT_TRUE(obj.has_value());
  EXPECT_EQ(obj->size(), 3u);
  EXPECT_FALSE(obj->empty());

  // Positional member access yields DomMember {key, value}.
  const auto [k0, v0] = (*obj)[0];
  EXPECT_EQ(k0, "first");
  EXPECT_EQ(v0.as<Int64>(), 1);

  const auto [k1, v1] = (*obj)[1];
  EXPECT_EQ(k1, "second");
  EXPECT_EQ(v1.as<String>(), "two");

  const auto [k2, v2] = (*obj)[2];
  EXPECT_EQ(k2, "third");
  EXPECT_EQ(v2[1].as<Bool>(), false);

  EXPECT_FALSE(static_cast<bool>((*obj)[-1]));
  EXPECT_FALSE(static_cast<bool>((*obj)[3]));
  EXPECT_EQ((*obj)["second"].as<String>(), "two");

  std::vector<std::string> keys;
  for (const auto [key, val] : *obj) {
    EXPECT_TRUE(static_cast<bool>(val));
    keys.emplace_back(key);
  }
  EXPECT_EQ(keys, (std::vector<std::string>{"first", "second", "third"}));

  const auto empty_obj = v["empty_obj"].as<Object>();
  ASSERT_TRUE(empty_obj.has_value());
  EXPECT_TRUE(empty_obj->empty());
  EXPECT_EQ(empty_obj->begin(), empty_obj->end());
}

TEST(GenericDom, SubDomViewReplayAndReencode) {
  constexpr std::string_view input =
      R"({"wrap":{"payload":{"id":99,"name":"carol","tags":["x","y"]}}})";

  Elem<decode::dom | store::assign, encode::dom> root;
  ASSERT_FALSE(decode_into<json::FastReader<>>(root, input));

  const DomView sub = root.value()["wrap"]["payload"];
  ASSERT_TRUE(sub.is<Object>());

  // Decode directly from a subDOM DomView via DomReader.
  TypedPayload typed;
  const auto dom_err = decode_into<DomReader>(typed, sub);
  ASSERT_FALSE(dom_err) << dom_err.detail;
  EXPECT_EQ(*typed.id, 99);
  EXPECT_EQ(*typed.name, "carol");
  EXPECT_EQ(*typed.tags, (std::vector<std::string>{"x", "y"}));

  // Encode directly from a subDOM DomView.
  std::string out;
  json::Writer<> writer(out);
  ASSERT_TRUE(hosq_encode_custom_value(sub, writer)) << writer.error().detail;
  EXPECT_EQ(out, R"({"id":99,"name":"carol","tags":["x","y"]})");
}

}  // namespace
