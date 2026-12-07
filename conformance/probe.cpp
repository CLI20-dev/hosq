// Standalone conformance probe for BSON, CBOR, FlexBuffers, MessagePack, and
// YAML. Kept outside tests/ so external conformance corpora stay decoupled from
// unit tests. Modes:
//   bson-decode
//   cbor-decode | cbor-encode
//   flexbuffers-decode | flexbuffers-encode
//   msgpack-decode
//   yaml-decode | yaml-encode | yaml-stream
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "hosq/format/bson/reader.hh"
#include "hosq/format/cbor/reader.hh"
#include "hosq/format/cbor/writer.hh"
#include "hosq/format/flexbuffers/reader.hh"
#include "hosq/format/flexbuffers/writer.hh"
#include "hosq/format/json/simple_reader.hh"
#include "hosq/format/msgpack/reader.hh"
#include "hosq/format/yaml/reader.hh"
#include "hosq/format/yaml/writer.hh"
#include "hosq/hosq.hh"

namespace {

using namespace hosq;

auto read_stdin() -> std::string {
  std::string out;
  char buf[4096];
  while (const auto n = std::fread(buf, 1, sizeof(buf), stdin)) {
    out.append(buf, n);
  }
  return out;
}

void write_json_string(std::string& out, std::string_view sv) {
  static constexpr char hex[] = "0123456789abcdef";
  out.push_back('"');
  for (unsigned char c : sv) {
    switch (c) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\b':
        out += "\\b";
        break;
      case '\f':
        out += "\\f";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (c < 0x20) {
          out += "\\u00";
          out.push_back(hex[c >> 4]);
          out.push_back(hex[c & 0x0f]);
        } else {
          out.push_back(static_cast<char>(c));
        }
        break;
    }
  }
  out.push_back('"');
}

void write_hex(std::string& out, std::span<const std::byte> bytes) {
  static constexpr char hex[] = "0123456789abcdef";
  out.push_back('"');
  for (std::byte b : bytes) {
    const auto u = std::to_integer<unsigned char>(b);
    out.push_back(hex[u >> 4]);
    out.push_back(hex[u & 0x0f]);
  }
  out.push_back('"');
}

auto emit_bson_extension(bson::Reader<>& reader, bson::Reader<>::state_type& s,
                         std::string& out) -> bool {
  switch (s.scalar_marker) {
    case 0x07: {
      ObjectIdValue id;
      if (!reader.read_semantic(s, id)) return false;
      out += "{\"t\":\"oid\",\"v\":";
      write_hex(out, id.bytes);
      break;
    }
    case 0x09: {
      InstantValue time;
      if (!reader.read_semantic(s, time)) return false;
      out += "{\"t\":\"instant\",\"v\":[" + std::to_string(time.seconds) + "," +
             std::to_string(time.nanoseconds) + "]";
      break;
    }
    case 0x11: {
      BsonTimestampValue timestamp;
      if (!reader.read_semantic(s, timestamp)) return false;
      out += "{\"t\":\"timestamp\",\"v\":[" + std::to_string(timestamp.seconds) +
             "," + std::to_string(timestamp.increment) + "]";
      break;
    }
    case 0x13: {
      Decimal128Value decimal;
      if (!reader.read_semantic(s, decimal)) return false;
      out += "{\"t\":\"decimal128\",\"v\":";
      write_hex(out, decimal.bytes);
      break;
    }
    default: {
      // The BSON reader exposes the remaining extension types as opaque tokens.
      auto payload = s.input.substr(s.token.offset, s.token.length);
      out += "{\"t\":\"opaque\",\"marker\":" + std::to_string(s.scalar_marker) +
             ",\"v\":";
      write_hex(out, std::as_bytes(std::span(payload)));
      break;
    }
  }
  out.push_back('}');
  return true;
}

template <class Reader>
auto emit_value(Reader& reader, typename Reader::state_type& s, std::string& out)
    -> bool {
  const auto& tok = reader.current_token(s);
  if (tok.type == TokenType::ObjectBegin) {
    out += "{\"t\":\"obj\",\"v\":[";
    bool first = true;
    while (true) {
      if (!reader.next_token(s)) return false;
      if (reader.current_token(s).type == TokenType::ObjectEnd) break;
      if (!first) out.push_back(',');
      first = false;
      out.push_back('[');
      if (!emit_value(reader, s, out)) return false;
      out.push_back(',');
      if (!reader.next_token(s)) return false;
      if (!emit_value(reader, s, out)) return false;
      out.push_back(']');
    }
    out += "]}";
    return true;
  }
  if (tok.type == TokenType::ArrayBegin) {
    out += "{\"t\":\"arr\",\"v\":[";
    bool first = true;
    while (true) {
      if (!reader.next_token(s)) return false;
      if (reader.current_token(s).type == TokenType::ArrayEnd) break;
      if (!first) out.push_back(',');
      first = false;
      if (!emit_value(reader, s, out)) return false;
    }
    out += "]}";
    return true;
  }
  if (tok.type != TokenType::Scalar) return false;
  using C = ::hosq::detail::NativeContext;
  const auto ctx = static_cast<C>(tok.context);
  if (ctx == C::null) {
    out += "{\"t\":\"null\"}";
    return true;
  }
  if (ctx == C::boolean) {
    bool b = false;
    if (!reader.read_semantic(s, b)) return false;
    out += b ? "{\"t\":\"bool\",\"v\":true}" : "{\"t\":\"bool\",\"v\":false}";
    return true;
  }
  if (ctx == C::string) {
    std::string str;
    if (!reader.read_string(s, str)) return false;
    out += "{\"t\":\"str\",\"v\":";
    write_json_string(out, str);
    out.push_back('}');
    return true;
  }
  if (ctx == C::binary) {
    BytesValue bv;
    if constexpr (requires { reader.read_bytes(s, bv); }) {
      if (!reader.read_bytes(s, bv)) return false;
      out += "{\"t\":\"bytes\",\"v\":";
      write_hex(out, bv.value);
      if constexpr (std::same_as<Reader, bson::Reader<>>)
        out += ",\"subtype\":" + std::to_string(bv.subtype);
      out.push_back('}');
      return true;
    }
    return false;
  }
  if constexpr (std::same_as<Reader, bson::Reader<>>) {
    if (ctx == C::extension) return emit_bson_extension(reader, s, out);
  }
  if constexpr (std::same_as<Reader, msgpack::Reader<>>) {
    if (ctx == C::extension) {
      ExtensionValue ext;
      if (!reader.read_semantic(s, ext)) return false;
      if (ext.type == -1) {
        InstantValue timestamp;
        if (!reader.read_semantic(s, timestamp)) return false;
        out += "{\"t\":\"timestamp\",\"v\":[" +
               std::to_string(timestamp.seconds) + "," +
               std::to_string(timestamp.nanoseconds) + "]}";
      } else {
        out += "{\"t\":\"ext\",\"v\":[" + std::to_string(ext.type) + ",";
        write_hex(out, ext.payload);
        out += "]}";
      }
      return true;
    }
  }
  if (ctx == C::number) {
    SemanticNumber num;
    if (!reader.read_semantic(s, num)) return false;
    if (const auto* iv = std::get_if<std::int64_t>(&num.value)) {
      if constexpr (std::same_as<Reader, bson::Reader<>>) {
        out += s.scalar_marker == 0x10 ? "{\"t\":\"int32\",\"v\":"
                                       : "{\"t\":\"int64\",\"v\":";
      } else {
        out += "{\"t\":\"int\",\"v\":";
      }
      out += std::to_string(*iv);
      out.push_back('}');
      return true;
    }
    if (const auto* uv = std::get_if<std::uint64_t>(&num.value)) {
      out += "{\"t\":\"uint\",\"v\":";
      out += std::to_string(*uv);
      out.push_back('}');
      return true;
    }
    if (const auto* dv = std::get_if<double>(&num.value)) {
      out += "{\"t\":\"float\",\"v\":";
      if (std::isnan(*dv)) {
        out += "\"nan\"";
      } else if (std::isinf(*dv)) {
        out += std::signbit(*dv) ? "\"-inf\"" : "\"inf\"";
      } else {
        char buf[64];
        const auto res = std::to_chars(buf, buf + sizeof(buf), *dv);
        if (*dv == 0 && std::signbit(*dv))
          out += "-0.0";
        else
          out.append(buf, static_cast<std::size_t>(res.ptr - buf));
      }
      out.push_back('}');
      return true;
    }
  }
  return false;
}

template <class Reader>
auto run_decode(std::string_view input) -> int {
  Reader reader;
  typename Reader::state_type state{};
  reader.reset(state, input);
  if (reader.error(state)) {
    std::cerr << reader.error(state).detail << '\n';
    return 1;
  }
  if (!reader.next_token(state)) {
    std::cerr << reader.error(state).detail << '\n';
    return 1;
  }
  std::string out;
  if (!emit_value(reader, state, out)) {
    std::cerr << reader.error(state).detail << '\n';
    return 1;
  }
  if (!reader.next_token(state) ||
      reader.current_token(state).type != TokenType::End ||
      reader.error(state)) {
    std::cerr << (reader.error(state) ? reader.error(state).detail
                                      : "trailing data")
              << '\n';
    return 1;
  }
  std::cout << out << '\n';
  return 0;
}

// Report the logical node stream, including collection-valued mapping keys.
auto emit_yaml_events(yaml::Reader<>& reader, yaml::Reader<>::state_type& state)
    -> int {
  while (reader.next_token(state)) {
    std::string_view kind;
    switch (state.token.type) {
      case TokenType::ObjectBegin:
        kind = "+MAP";
        break;
      case TokenType::ObjectEnd:
        kind = "-MAP";
        break;
      case TokenType::ArrayBegin:
        kind = "+SEQ";
        break;
      case TokenType::ArrayEnd:
        kind = "-SEQ";
        break;
      case TokenType::Scalar:
        kind = "=VAL";
        break;
      case TokenType::End:
        return 0;
      default:
        return 1;
    }
    std::string line = "[";
    write_json_string(line, kind);
    line.push_back(',');
    write_json_string(line, state.tag);
    if (state.token.type == TokenType::Scalar) {
      line.push_back(',');
      write_json_string(line, reader.current_string(state));
    }
    std::cout << line << "]\n";
  }
  std::cerr << reader.error(state).detail << '\n';
  return 1;
}

auto run_yaml_stream(std::string_view input) -> int {
  yaml::Reader<> reader;
  yaml::Reader<>::state_type state;
  reader.reset_stream(state, input);
  while (reader.next_document(state)) {
    std::cout << "[\"+DOC\"]\n";
    if (emit_yaml_events(reader, state) != 0) return 1;
    std::cout << "[\"-DOC\"]\n";
  }
  if (const auto error = reader.error(state)) {
    std::cerr << error.detail << '\n';
    return 1;
  }
  return 0;
}

// Simple JSON-to-Writer encoder for JSON emitted by Python interop tests.
template <class Writer>
auto encode_json_node(json::SimpleReader& r, json::SimpleReader::state_type& s,
                      Writer& w) -> bool {
  const auto& tok = r.current_token(s);
  if (tok.type == TokenType::ObjectBegin) {
    if (!w.write({0, TokenType::ObjectBegin, 0}).empty() || w.error())
      return false;
    while (true) {
      if (!r.next_token(s)) return false;
      if (r.current_token(s).type == TokenType::ObjectEnd) break;
      std::string key;
      DecodeContext<void, json::SimpleReader> ctx{r, s};

      struct ScalarTag {};

      if (!ext::DecodeSemanticScalar<json::SimpleReader>{}(ScalarTag{}, ctx,
                                                           key))
        return false;
      if (!w.write_string(key)) return false;
      if (!r.next_token(s)) return false;
      if (!encode_json_node(r, s, w)) return false;
    }
    (void)w.write({0, TokenType::ObjectEnd, 0});
    return !w.error();
  }
  if (tok.type == TokenType::ArrayBegin) {
    (void)w.write({0, TokenType::ArrayBegin, 0});
    if (w.error()) return false;
    while (true) {
      if (!r.next_token(s)) return false;
      if (r.current_token(s).type == TokenType::ArrayEnd) break;
      if (!encode_json_node(r, s, w)) return false;
    }
    (void)w.write({0, TokenType::ArrayEnd, 0});
    return !w.error();
  }
  if (tok.type == TokenType::Scalar) {
    DecodeContext<void, json::SimpleReader> ctx{r, s};
    if (tok.context == static_cast<std::uint8_t>(JsonTokenContext::string)) {
      std::string str;

      struct ScalarTag {};

      if (!ext::DecodeSemanticScalar<json::SimpleReader>{}(ScalarTag{}, ctx,
                                                           str))
        return false;
      return w.write_string(str);
    }
    const auto sv = r.input(s).as_string_view().substr(tok.offset, tok.length);
    if (sv == "null") return w.write_null();
    if (sv == "true") return w.write_boolean(true);
    if (sv == "false") return w.write_boolean(false);
    if (sv.find_first_of(".eE") == std::string_view::npos) {
      if (!sv.empty() && sv.front() == '-') {
        std::int64_t iv = 0;
        const auto res = std::from_chars(sv.data(), sv.data() + sv.size(), iv);
        if (res.ec == std::errc{} && res.ptr == sv.data() + sv.size())
          return w.write_number(iv);
      } else {
        std::uint64_t uv = 0;
        const auto res = std::from_chars(sv.data(), sv.data() + sv.size(), uv);
        if (res.ec == std::errc{} && res.ptr == sv.data() + sv.size())
          return w.write_number(uv);
      }
    }
    double dv = 0.0;
    const auto res = std::from_chars(sv.data(), sv.data() + sv.size(), dv);
    if (res.ec == std::errc{} && res.ptr == sv.data() + sv.size())
      return w.write_number(dv);
  }
  return false;
}

template <class Writer>
auto run_encode(std::string_view json_in) -> int {
  json::SimpleReader r;
  json::SimpleReader::state_type s{};
  r.reset(s, json_in);
  if (!r.next_token(s)) return 1;
  std::string out;
  Writer w(out);
  if (!encode_json_node(r, s, w)) {
    std::cerr << w.error().detail << '\n';
    return 1;
  }
  (void)w.write({0, TokenType::End, 0});
  if (w.error()) {
    std::cerr << w.error().detail << '\n';
    return 1;
  }
  std::fwrite(out.data(), 1, out.size(), stdout);
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: probe <format>-<decode|encode>\n";
    return 2;
  }
  const std::string_view mode = argv[1];
  const std::string input = read_stdin();
  if (mode == "bson-decode") return run_decode<bson::Reader<>>(input);
  if (mode == "cbor-decode") return run_decode<cbor::Reader<>>(input);
  if (mode == "cbor-encode") return run_encode<cbor::Writer<>>(input);
  if (mode == "flexbuffers-decode")
    return run_decode<flexbuffers::Reader<>>(input);
  if (mode == "flexbuffers-encode")
    return run_encode<flexbuffers::Writer<>>(input);
  if (mode == "msgpack-decode") return run_decode<msgpack::Reader<>>(input);
  if (mode == "yaml-stream") return run_yaml_stream(input);
  if (mode == "yaml-decode") return run_decode<yaml::Reader<>>(input);
  if (mode == "yaml-encode") return run_encode<yaml::Writer<>>(input);
  std::cerr << "unknown mode: " << mode << '\n';
  return 2;
}
