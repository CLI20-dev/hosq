#pragma once

#include "workloads/model.hh"

namespace hosq_bench::workloads {

struct TranslationMap {
  std::string locale;
  std::string fallback_locale;
  std::map<std::string, std::string> messages;
};

struct TranslationMapFields {
  hosq::Field<"locale", t::OwnedString> locale;
  hosq::Field<"fallback_locale", t::OwnedString> fallback_locale;
  hosq::Field<"messages", t::Mapping<t::OwnedString, t::OwnedString>> messages;
};

}  // namespace hosq_bench::workloads
