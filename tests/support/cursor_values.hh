#pragma once

#include <string>

#include "hosq/hosq.hh"

// Cursor-level tests deliberately exercise user-defined mutable destinations
// without a Document. They must not borrow a temporary input or reader scratch.
namespace cursor_test {

using namespace hosq;
inline constexpr auto text = decode::string_source | construct<std::string> |
                             decode::detail::json_unescape | decode::detail::toml_unescape |
                             decode::detail::yaml_unescape | step<validate::detail::ReaderUtf8Impl>;
using Text = Elem<scan::scalar | text | store::assign, encode::value>;
template <class E>
using List = Elem<step<decode::detail::TypedArrayImpl<E>> | store::assign,
                  step<encode::detail::TypedArrayImpl<E>>>;

}  // namespace cursor_test
