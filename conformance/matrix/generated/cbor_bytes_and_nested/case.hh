#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::cbor_bytes_and_nested {

using namespace hosq;
namespace t = hosq::types;

struct Schema {
  hosq::Optional<"payload", t::Bytes> payload_0;
  hosq::Optional<"empty_bin", t::Bytes> empty_bin_1;
  hosq::Optional<"label", t::String> label_2;
};

}  // namespace matrix_cases::cbor_bytes_and_nested
