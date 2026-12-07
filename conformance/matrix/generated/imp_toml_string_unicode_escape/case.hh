#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_string_unicode_escape {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"delta-1", t::String> delta_1_0;
  hosq::Optional<"delta-2", t::String> delta_2_1;
  hosq::Optional<"a", t::String> a_2;
  hosq::Optional<"b", t::String> b_3;
  hosq::Optional<"c", t::String> c_4;
  hosq::Optional<"null-1", t::String> null_1_5;
  hosq::Optional<"null-2", t::String> null_2_6;
  hosq::Optional<"ml-delta-1", t::String> ml_delta_1_7;
  hosq::Optional<"ml-delta-2", t::String> ml_delta_2_8;
  hosq::Optional<"ml-a", t::String> ml_a_9;
  hosq::Optional<"ml-b", t::String> ml_b_10;
  hosq::Optional<"ml-c", t::String> ml_c_11;
  hosq::Optional<"ml-null-1", t::String> ml_null_1_12;
  hosq::Optional<"ml-null-2", t::String> ml_null_2_13;
};

}  // namespace matrix_cases::imp_toml_string_unicode_escape
