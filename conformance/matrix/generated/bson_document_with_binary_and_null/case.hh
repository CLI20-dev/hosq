#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::bson_document_with_binary_and_null {

using namespace hosq;
namespace t = hosq::types;

struct Schema_meta_3_1 {
  hosq::Optional<"score", t::Float64> score_0;
  hosq::Optional<"ok", t::Bool> ok_1;
};

struct Schema {
  hosq::Optional<"id", t::Int64> id_0;
  hosq::Optional<"raw", t::Bytes> raw_1;
  hosq::Optional<"deleted_at", t::Null> deleted_at_2;
  hosq::Optional<"meta",
                 Elem<scan::object | decode::to<Schema_meta_3_1> | store::assign,
                      encode::value>>
      meta_3;
};

}  // namespace matrix_cases::bson_document_with_binary_and_null
