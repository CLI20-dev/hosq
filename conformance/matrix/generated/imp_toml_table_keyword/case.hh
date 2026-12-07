#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_toml_table_keyword {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"true", t::Mapping<t::String, t::Int64>> true_0;
  hosq::Optional<"false", t::Mapping<t::String, t::Int64>> false_1;
  hosq::Optional<"inf", t::Mapping<t::String, t::Int64>> inf_2;
  hosq::Optional<"nan", t::Mapping<t::String, t::Int64>> nan_3;
};

}  // namespace matrix_cases::imp_toml_table_keyword
