#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "hosq/hosq.hh"

namespace hosq_bench::workloads {
namespace t = hosq::types;
template <class Record>
using Object = hosq::Elem<hosq::scan::object | hosq::decode::to<Record> |
                              hosq::store::assign,
                          hosq::encode::value>;

}  // namespace hosq_bench::workloads
