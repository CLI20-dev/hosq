#pragma once

#include "workloads/model.hh"

namespace hosq_bench::workloads {

struct Listener {
  std::string host;
  std::uint16_t port;
  bool encrypted;
};

struct ListenerFields {
  hosq::Field<"host", t::OwnedString> host;
  hosq::Field<"port", t::Uint16> port;
  hosq::Field<"encrypted", t::Bool> encrypted;
};

struct Policy {
  std::uint32_t max_attempts;
  std::uint32_t backoff_ms;
};

struct PolicyFields {
  hosq::Field<"max_attempts", t::Uint32> max_attempts;
  hosq::Field<"backoff_ms", t::Uint32> backoff_ms;
};

struct ServiceConfig {
  std::string service;
  Listener listen;
  Policy retry;
  bool enabled;
  std::vector<std::string> origins;
};

struct ServiceConfigFields {
  hosq::Field<"service", t::OwnedString> service;
  hosq::Field<"listen", Object<ListenerFields>> listen;
  hosq::Field<"retry", Object<PolicyFields>> retry;
  hosq::Field<"enabled", t::Bool> enabled;
  hosq::Field<"origins", t::Vector<t::OwnedString>> origins;
};

}  // namespace hosq_bench::workloads
