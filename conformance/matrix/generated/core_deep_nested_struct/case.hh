#pragma once

#include "hosq/hosq.hh"

namespace matrix_cases::core_deep_nested_struct {

using namespace hosq;
namespace t = hosq::types;

struct Schema_cluster_1_1_primary_1_2_limits_2_3 {
  hosq::Optional<"max_conn", t::Int64> max_conn_0;
  hosq::Optional<"tls", t::Bool> tls_1;
};

struct Schema_cluster_1_1_primary_1_2 {
  hosq::Optional<"host", t::String> host_0;
  hosq::Optional<"port", t::Uint64> port_1;
  hosq::Optional<
      "limits",
      Elem<scan::object | decode::to<Schema_cluster_1_1_primary_1_2_limits_2_3> |
               store::assign,
           encode::value>>
      limits_2;
};

struct Schema_cluster_1_1 {
  hosq::Optional<"region", t::String> region_0;
  hosq::Optional<"primary",
                 Elem<scan::object | decode::to<Schema_cluster_1_1_primary_1_2> |
                          store::assign,
                      encode::value>>
      primary_1;
  hosq::Optional<"tags", t::Array<t::String>> tags_2;
};

struct Schema {
  hosq::Optional<"service", t::String> service_0;
  hosq::Optional<"cluster", Elem<scan::object | decode::to<Schema_cluster_1_1> |
                                     store::assign,
                                 encode::value>>
      cluster_1;
};

}  // namespace matrix_cases::core_deep_nested_struct
