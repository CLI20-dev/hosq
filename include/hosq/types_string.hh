#pragma once

#include <string>

#include "hosq/pipeline/detail/scalar_value.hh"
#include "hosq/pipeline/string.hh"
#include "hosq/pipeline/validate.hh"
#include "hosq/pipeline_util.hh"

namespace hosq::types::detail {

inline constexpr auto string_decoder =
    decode::string_source | construct<std::string> | decode::json_unescape |
    decode::toml_unescape | decode::yaml_unescape | validate::utf8;

}  // namespace hosq::types::detail

namespace hosq::types {

using String = detail::ScalarValue<detail::string_decoder>;

}  // namespace hosq::types
