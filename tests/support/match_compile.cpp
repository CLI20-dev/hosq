// Compile each schema with a valid field first, then substitute a matcher
// outside Variant. Use the same public parse call in both builds.
#include "hosq/format/json/reader.hh"
#include "hosq/hosq.hh"

using namespace hosq;
namespace t = hosq::types;
using Candidate =
    Elem<scan::scalar | decode::integer<int> | match::literal<1> | store::assign, encode::value>;

template <class T>
struct Nested {
  Field<"n", T> number;
};

template <class T>
struct OptionalNumber {
  Optional<"n", T> number;
};

template <class T>
void check_parse() {
  Document<T> doc;
  doc.assign("1");
  (void)parse<json::Reader<>>(doc);
}

void check_schema() {
#if defined(HOSQ_MATCH_ROOT)
  check_parse<Candidate>();
#elif defined(HOSQ_MATCH_ARRAY)
  check_parse<t::Array<Candidate>>();
#elif defined(HOSQ_MATCH_MAPPING)
  check_parse<t::Mapping<t::String, Candidate>>();
#elif defined(HOSQ_MATCH_OPTIONAL)
  check_parse<OptionalNumber<Candidate>>();
#elif defined(HOSQ_MATCH_NESTED)
  check_parse<Nested<Nested<Candidate>>>();
#else
  using Choice = t::Variant<Candidate, t::Int64>;
  check_parse<Choice>();
  check_parse<t::Array<Choice>>();
  check_parse<t::Mapping<t::String, Choice>>();
  check_parse<OptionalNumber<Choice>>();
  check_parse<Nested<Nested<Choice>>>();
#endif
}
