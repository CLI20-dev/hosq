#include <algorithm>
#include <cassert>
#include <concepts>
#include <hosq/format/json/reader.hh>
#include <hosq/format/msgpack/reader.hh>
#include <hosq/format/msgpack/writer.hh>
#include <hosq/hosq.hh>
#include <string>
#include <vector>
using namespace hosq;
namespace t = hosq::types;
constexpr auto integer = scan::scalar | decode::integer<int>;
constexpr auto one = integer | match::literal<1>;
template <auto P>
using Series = Elem<scan::array | decode::detail::collect<P> | store::assign,
                    encode::value>;
using Batch = t::Vector<t::Variant<Series<one>, Series<integer>>>;
using Reversed = t::Vector<t::Variant<Series<integer>, Series<one>>>;
static_assert(std::same_as<Series<one>::storage_type, std::vector<int>>);
static_assert(std::same_as<Series<integer>::storage_type, std::vector<int>>);

struct Reading {
  hosq::Field<"station", t::Uint64> id;
  hosq::Field<"samples", t::Vector<t::Int32>> values;
};

int main() {
  Document<Batch> empty_doc;
  empty_doc.assign("[[]]");
  if (parse<json::Reader<>>(empty_doc)) return 4;
  auto& empty = *empty_doc;
  assert(empty->size() == 1);
  assert((*empty)[0].index() == 0);
  Document<Reversed> reversed_doc;
  reversed_doc.assign("[[1,1],[1,2]]");
  if (parse<json::Reader<>>(reversed_doc)) return 5;
  auto& reversed = *reversed_doc;
  assert(reversed->size() == 2);
  assert((*reversed)[0].index() == 0 && (*reversed)[1].index() == 0);
  Document<Reading> reading_doc;
  reading_doc.assign(R"({"samples":[1,2],"station":3})");
  if (parse<json::Reader<>>(reading_doc)) return 6;
  auto& reading = *reading_doc;
  assert(*reading.id == 3);

  Document<Batch> b_doc;
  b_doc.assign("[[1,1],[1,2]]");
  if (parse<json::Reader<>>(b_doc)) return 1;
  auto& b = *b_doc;
  assert(b->size() == 2);
  assert((*b)[0].index() == 0 && (*b)[1].index() == 1);
  assert(std::get<1>((*b)[1]).at(0) == 1);
  std::string bytes;
  if (dump<msgpack::Writer<>>(b, bytes)) return 2;
  Document<Batch> copy_doc;
  copy_doc.assign(bytes);
  if (parse<msgpack::Reader<>>(copy_doc)) return 3;
  auto& copy = *copy_doc;
  assert(std::ranges::equal(*b, *copy));
}
