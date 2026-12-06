#pragma once

#include "hosq/element.hh"
#include "hosq/pipeline/encode.hh"
#include "hosq/pipeline/scan.hh"
#include "hosq/pipeline/store.hh"

namespace hosq::types::detail {

template <auto Decode>
using ScalarValue = Elem<scan::scalar | Decode | store::assign, encode::value>;

}  // namespace hosq::types::detail
