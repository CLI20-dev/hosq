#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_bson_document_0 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"x", t::Mapping<t::String, t::Int64>> x_0;
};

}  // namespace matrix_cases::imp_bson_document_0
