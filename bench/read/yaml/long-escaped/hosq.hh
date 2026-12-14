#pragma once

#include <hosq.hh>

#include "hosq/format/yaml/reader.hh"
#include "hosq/format/yaml/writer.hh"

namespace hosq_bench::read_yaml::long_escaped {

using HosqDocument = HosqDoc;
template <class T>
using HosqReader = HosqCodec<hosq::yaml::Reader<>, hosq::yaml::Writer<>, T>;

}  // namespace hosq_bench::read_yaml::long_escaped
