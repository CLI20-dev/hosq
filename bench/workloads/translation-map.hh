#pragma once

#include "workloads/model.hh"

namespace hosq_bench::workloads {

struct TranslationMap {
  std::string locale;
  std::string fallback_locale;
  std::map<std::string, std::string> messages;
};

struct TranslationMapFields {
  hosq::Field<"locale", t::String> locale;
  hosq::Field<"fallback_locale", t::String> fallback_locale;
  hosq::Field<"messages", t::Mapping<t::String, t::String>> messages;
};

}  // namespace hosq_bench::workloads
