#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::imp_cbor_vec_81 {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"Fun", t::Bool> Fun_0;
  hosq::Optional<"Amt", t::Int64> Amt_1;
};

}  // namespace matrix_cases::imp_cbor_vec_81
