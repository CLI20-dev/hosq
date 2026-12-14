#pragma once

#include <hosq.hh>

#include "hosq/format/cbor/reader.hh"
#include "hosq/format/cbor/writer.hh"

namespace hosq_bench::read_cbor::long_mixed64 {

using HosqDocument = HosqDoc;
template <class T>
using HosqReader = HosqCodec<hosq::cbor::Reader<>, hosq::cbor::Writer<>, T>;

}  // namespace hosq_bench::read_cbor::long_mixed64
