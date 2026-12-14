#include <cassert>
#include <hosq/format/json/reader.hh>
#include <hosq/hosq.hh>
#include <string_view>
#include <type_traits>

using namespace hosq;

struct Store {
  template <class T>
  using storage_type = T;
  static inline int observed{}, writable{};

  template <class C>
  void operator()(std::string_view x, const C& ctx) const {
    ctx.value() = x;
    ++observed;
  }

  template <class C>
  void operator()(std::string_view x, C& ctx) const {
    ctx.value() = x;
    ++writable;
  }
};

struct MutableOnly {
  template <class T>
  using storage_type = T;

  template <class C>
    requires(!std::is_const_v<C>)
  void operator()(std::string_view x, C& ctx) const {
    ctx.value() = x;
    ++Store::writable;
  }
};

using R = json::FastReader<>;
using Context = DecodeContext<std::string_view, R>;
template <class F>
using Value = Elem<scan::scalar | decode::string_view | step<F>, noop_encoder>;

template <class F>
struct Record {
  Entry<Key<"id">, Value<F>> id;
};

static_assert(Value<Store>::decoder_const_invokable<Context>);
static_assert(!Value<MutableOnly>::decoder_const_invokable<Context>);

struct A {
  std::string_view text;
};

struct B {
  std::string_view text;
};

struct Tag {
  static inline int a{}, b{};

  template <class C>
  A operator()(std::string_view x, const C&) const {
    ++a;
    return {x};
  }

  template <class C>
    requires(!std::is_const_v<C>)
  B operator()(std::string_view x, C&) const {
    ++b;
    return {x};
  }
};

template <bool AllowA>
struct Finish {
  template <class>
  using storage_type = std::string_view;

  template <class C>
  void operator()(A x, const C& ctx) const
    requires AllowA
  {
    ctx.value() = x.text;
  }

  template <class C>
  void operator()(B x, const C& ctx) const {
    ctx.value() = x.text;
  }
};

template <bool AllowA>
using Tagged =
    Elem<scan::scalar | decode::string_view | step<Tag> | step<Finish<AllowA>>,
         noop_encoder>;

static_assert(Tagged<true>::decoder_const_invokable<Context>);
static_assert(!Tagged<false>::decoder_const_invokable<Context>);

int main() {
  Document<Tagged<true>> either_doc;
  Document<Tagged<false>> only_b_doc;
  either_doc.assign(R"("text")");
  if (parse<R>(either_doc)) return 3;
  auto& either = *either_doc;
  assert(*either == "text" && Tag::a == 1 && Tag::b == 0);
  only_b_doc.assign(R"("text")");
  if (parse<R>(only_b_doc)) return 4;
  auto& only_b = *only_b_doc;
  assert(*only_b == "text" && Tag::a == 1 && Tag::b == 1);

  Document<Record<Store>> a_doc;
  Document<Record<MutableOnly>> b_doc;
  constexpr auto input = R"({"id":"text"})";
  a_doc.assign(input);
  if (parse<R>(a_doc)) return 1;
  auto& a = *a_doc;
  assert(*a.id == "text" && Store::observed == 1 && Store::writable == 0);
  b_doc.assign(input);
  if (parse<R>(b_doc)) return 2;
  auto& b = *b_doc;
  assert(*b.id == "text" && Store::observed == 1 && Store::writable == 1);
}
