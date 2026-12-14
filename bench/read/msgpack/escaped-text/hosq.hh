#pragma once

#include <hosq.hh>

#include "hosq/format/msgpack/reader.hh"
#include "hosq/format/msgpack/writer.hh"

namespace hosq_bench::read_msgpack::escaped_text {

using HosqDocument = HosqDoc;
template <class T>
using HosqReader =
    HosqCodec<hosq::msgpack::Reader<>, hosq::msgpack::Writer<>, T>;

}  // namespace hosq_bench::read_msgpack::escaped_text
