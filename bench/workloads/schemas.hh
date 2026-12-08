#pragma once

#include "workloads/order-ledger.hh"
#include "workloads/route-network.hh"
#include "workloads/service-config.hh"
#include "workloads/station-window.hh"
#include "workloads/translation-map.hh"

namespace hosq_bench::workloads {

template <class Register>
void for_each_schema(Register&& add) {
  add.template operator()<ServiceConfigFields, ServiceConfig>("service-config");
  add.template operator()<StationWindowFields, StationWindow>("station-window");
  add.template operator()<OrderLedgerFields, OrderLedger>("order-ledger");
  add.template operator()<TranslationMapFields, TranslationMap>(
      "translation-map");
  add.template operator()<RouteNetworkFields, RouteNetwork>("route-network");
}

}  // namespace hosq_bench::workloads
