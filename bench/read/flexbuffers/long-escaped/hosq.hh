#pragma once

#include <hosq.hh>

#include "hosq/format/flexbuffers/reader.hh"
#include "hosq/format/flexbuffers/writer.hh"

namespace hosq_bench::read_flexbuffers::long_escaped {

using HosqDocument = HosqDoc;
template <class T>
using HosqReader =
    HosqCodec<hosq::flexbuffers::Reader<>, hosq::flexbuffers::Writer<>, T>;

}  // namespace hosq_bench::read_flexbuffers::long_escaped
