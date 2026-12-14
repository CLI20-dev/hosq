// Compile-only regression workload for constant-key handler debug information.
// Keep wide schemas, nested mappings/arrays, captured JSON and multiple roots in
// one translation unit. No application code or external dependencies are needed.
#include <string>
#include <string_view>

#include "hosq/format/json/reader.hh"
#include "hosq/hosq.hh"

namespace compile_time {
namespace t = hosq::types;

// The comparison can target headers from before hosq::Optional was introduced.
#if __has_include("hosq/field.hh")
#if __has_include("hosq/detail/document_storage.hh")
namespace v {

using namespace hosq::types;
using String = t::OwnedString;
template <class E>
using Array = t::Vector<E>;

}  // namespace v
#else
namespace v = t;
#endif
using hosq::Optional;
#else
namespace v = t::value;
template <hosq::StringLiteral K, class E, auto... Options>
using Optional =
    t::Field<K,
             hosq::Elem<hosq::step<hosq::decode::detail::TypedValueImpl<E>> |
                            hosq::store::once,
                        hosq::step<hosq::encode::detail::TypedOptionalImpl<E>>>,
             t::omit_absent, t::allow_missing, Options...>;
#endif

template <class S>
using Object =
    hosq::Elem<hosq::scan::object | hosq::decode::to<S> | hosq::store::assign,
               hosq::encode::value>;
#if __has_include("hosq/detail/dom_parse.hh")
using Json = t::Dom;
using Number = t::Float64;
#else
using Json =
    hosq::Elem<hosq::decode::dom | hosq::store::assign, hosq::encode::dom>;
using Number = hosq::Elem<hosq::scan::scalar | hosq::decode::number<double> |
                              hosq::store::assign,
                          hosq::encode::value>;
#endif

struct Position {
  Optional<"x", Number> x;
  Optional<"y", Number> y;
  Optional<"hidden", v::Bool> hidden;
};

struct Ports {
  Optional<"inputs", Object<Position>> inputs;
  Optional<"outputs", Object<Position>> outputs;
};

struct Note {
  Optional<"id", v::String> id;
  Optional<"scope", v::String> scope;
  Optional<"text", v::String> text;
  Optional<"color", v::String> color;
  Optional<"x", Number> x;
  Optional<"y", Number> y;
  Optional<"width", Number> width;
  Optional<"height", Number> height;
  Optional<"fontSize", Number> font_size;
};

struct Layout {
  Optional<"flow", v::String> flow;
  Optional<"positions", v::Mapping<v::String, Object<Position>>> positions;
  Optional<"ports", v::Mapping<v::String, Object<Ports>>> ports;
  Optional<"boundary", Object<Ports>> boundary;
  Optional<"notes", v::Array<Object<Note>>> notes;
  Optional<"panels", v::Mapping<v::String, Object<Position>>> panels;
  Optional<"groups", v::Array<Object<Ports>>> groups;
};

struct Parameter {
  Optional<"name", v::String> name;
  Optional<"type", v::String> type;
  Optional<"data", Json> data;
  Optional<"enabled", v::Bool> enabled;
};

struct Definition {
  Optional<"name", v::String> name;
  Optional<"description", v::String> description;
  Optional<"language", v::String> language;
  Optional<"template", v::String> template_name;
  Optional<"parameters", v::Array<Object<Parameter>>> parameters;
  Optional<"inputs", v::Array<Object<Ports>>> inputs;
  Optional<"trigger", v::String> trigger;
  Optional<"limit", v::Uint64> limit;
  Optional<"timeout", Json> timeout;
  Optional<"buildTimeout", Json> build_timeout;
  Optional<"record", v::Bool> record;
  Optional<"retain", v::Bool> retain;
  Optional<"output", v::String> output;
  Optional<"filesystem", v::Bool> filesystem;
  Optional<"sandbox", v::Bool> sandbox;
  Optional<"reuse", v::Bool> reuse;
  Optional<"network", v::Bool> network;
  Optional<"markdown", v::Bool> markdown;
  Optional<"folders", v::Array<Object<Parameter>>> folders;
};

struct Project {
  Optional<"name", v::String> name;
  Optional<"path", v::String> path;
  Optional<"connections", v::Array<Object<Ports>>> connections;
  Optional<"save", v::Bool> save;
  Optional<"canvas", Object<Layout>> canvas;
  Optional<"boundary", Object<Ports>> boundary;
};

struct Metadata {
  Optional<"description", v::String> description;
  Optional<"content", v::String> content;
  Optional<"context", v::String> context;
  Optional<"origin", v::String> origin;
  Optional<"inputs", v::Array<Object<Parameter>>> inputs;
  Optional<"outputs", v::Array<Object<Parameter>>> outputs;
};

struct Link {
  Optional<"external", v::String> external;
};

#if __has_include("hosq/detail/dom_parse.hh")
template <class T>
auto Decode(std::string_view text, hosq::Document<T>& output) -> hosq::Error {
  hosq::Document<> dom;
  dom.assign(text);
  if (auto e = hosq::parse<hosq::json::Reader<>>(dom)) return e;
  output.assign(dom->view());
  return hosq::parse<hosq::DomReader>(output);
}

template auto Decode(std::string_view, hosq::Document<Project>&) -> hosq::Error;
template auto Decode(std::string_view, hosq::Document<Layout>&) -> hosq::Error;
template auto Decode(std::string_view, hosq::Document<Definition>&)
    -> hosq::Error;
template auto Decode(std::string_view, hosq::Document<Metadata>&) -> hosq::Error;
template auto Decode(std::string_view, hosq::Document<Link>&) -> hosq::Error;
#else
template <class T>
auto Decode(std::string_view text, T& output) -> hosq::Error {
  Json dom;
  if (auto error =
          hosq::decode_document_into<hosq::json::FastReader<>>(dom, text))
    return error;
  return hosq::decode_into<hosq::DomReader>(output, dom.value());
}

template auto Decode(std::string_view, Project&) -> hosq::Error;
template auto Decode(std::string_view, Layout&) -> hosq::Error;
template auto Decode(std::string_view, Definition&) -> hosq::Error;
template auto Decode(std::string_view, Metadata&) -> hosq::Error;
template auto Decode(std::string_view, Link&) -> hosq::Error;
#endif

}  // namespace compile_time
