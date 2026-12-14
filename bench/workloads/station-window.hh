#pragma once

#include "workloads/model.hh"

namespace hosq_bench::workloads {

template <template <class...> class Array>
struct StationColumns {
  std::string station_code;
  std::int64_t first_epoch_ms;
  std::uint32_t sample_period_ms;
  Array<double> celsius;
  Array<std::int32_t> pressure_pa;
  Array<std::int32_t> quality_flags;
};

using StationWindow = StationColumns<std::vector>;

struct StationWindowFields {
  hosq::Field<"station_code", t::OwnedString> station_code;
  hosq::Field<"first_epoch_ms", t::Int64> first_epoch_ms;
  hosq::Field<"sample_period_ms", t::Uint32> sample_period_ms;
  hosq::Field<"celsius", t::Vector<t::Float64>> celsius;
  hosq::Field<"pressure_pa", t::Vector<t::Int32>> pressure_pa;
  hosq::Field<"quality_flags", t::Vector<t::Int32>> quality_flags;
};

}  // namespace hosq_bench::workloads
