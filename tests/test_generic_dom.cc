#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "hosq/dom.hh"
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

namespace {

using namespace hosq;

struct ExtractTitleFn {
  auto operator()(const Dom& dom) const -> std::string {
    if (const auto title = dom.at("title")) {
      if (const auto sv = title->as_string()) return std::string(*sv);
    }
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
  ASSERT_TRUE((*env.payload).is_object());
  EXPECT_EQ((*env.payload).size(), 3u);

  const auto id = (*env.payload).at("id");
  ASSERT_TRUE(id.has_value());
  EXPECT_EQ(id->as_int64(), 42);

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
    ASSERT_TRUE(arr.is_array());
    ASSERT_EQ(arr.size(), 5u);
    const auto integer = arr.at(0);
    ASSERT_TRUE(integer.has_value());
    EXPECT_EQ(integer->as_int64(), 1);
    const auto boolean = arr.at(1);
    ASSERT_TRUE(boolean.has_value());
    EXPECT_EQ(boolean->as_bool(), true);
    const auto text = arr.at(2);
    ASSERT_TRUE(text.has_value());
    EXPECT_EQ(text->as_string(), "hi");
    const auto null = arr.at(3);
    ASSERT_TRUE(null.has_value());
    EXPECT_TRUE(null->is_null());
    const auto real = arr.at(4);
    ASSERT_TRUE(real.has_value());
    const auto number = real->as_double();
    ASSERT_TRUE(number.has_value());
    EXPECT_DOUBLE_EQ(*number, 3.5);
  }
  {
    EnvelopeWithScalarDom env;
    const auto err =
        decode_into<json::FastReader<>>(env, R"({"value":"line1\nline2"})");
    ASSERT_FALSE(err) << err.detail;
    EXPECT_EQ((*env.value).as_string(), "line1\nline2");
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
  ASSERT_TRUE(root.value().is_object());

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
    ASSERT_TRUE(d.is_object());
    const auto bin = d.at("bin");
    ASSERT_TRUE(bin.has_value());
    EXPECT_EQ(bin->as_binary(), *src.bin);
    const auto ts = d.at("ts");
    ASSERT_TRUE(ts.has_value());
    EXPECT_EQ(ts->as<InstantValue>(), *src.ts);
    const auto ext = d.at("ext");
    ASSERT_TRUE(ext.has_value());
    EXPECT_EQ(ext->as<ExtensionValue>(), *src.ext);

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
    const auto expect_kind = [&](std::string_view key, DomKind kind) -> void {
      const auto member = d.at(key);
      ASSERT_TRUE(member.has_value()) << key;
      EXPECT_EQ(member->kind(), kind) << key;
    };
    expect_kind("d", DomKind::LocalDate);
    expect_kind("t", DomKind::LocalTime);
    expect_kind("dt", DomKind::LocalDateTime);
    expect_kind("odt", DomKind::OffsetDateTime);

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

}  // namespace
