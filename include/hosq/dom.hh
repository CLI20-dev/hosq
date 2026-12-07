#pragma once

#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "hosq/bytes_view.hh"
#include "hosq/detail/native_encode.hh"
#include "hosq/error.hh"
#include "hosq/extended_value_types.hh"
#include "hosq/reader_base.hh"
#include "hosq/scalar_codec.hh"
#include "hosq/token.hh"
#include "hosq/value_types.hh"
#include "hosq/writer_base.hh"

/*******************************************************************************
 * Public API
 ******************************************************************************/

namespace hosq {

enum class DomKind : std::uint8_t {
  Null = 0,
  Bool,
  Int64,
  Uint64,
  Double,
  String,
  Binary,
  Array,
  Object,
  Instant,
  LocalDate,
  LocalTime,
  LocalDateTime,
  OffsetDateTime,
  Decimal128,
  ObjectId,
  BsonTimestamp,
  Extension,
};

struct DomMember;
class DomView;
class DomArrayView;
class DomObjectView;
class Dom;

template <DomKind K>
struct DomKindValueType;

template <DomKind K>
using DomKindValueT = typename DomKindValueType<K>::type;

namespace ext {

/// Default format-independent DOM encoding fallback. Format writers may
/// specialize this extension point for direct tape serialization.
template <class W>
struct EncodeDom {
  auto operator()(DomView dom, W& writer) const -> bool;
};

}  // namespace ext

namespace detail {

struct DomInternalAccess;
struct DomNode;
struct DomData;

template <class W>
auto encode_dom_value(DomView dom, W& writer) -> bool;

}  // namespace detail

/// Non-owning view over a self-contained DOM subtree (a span of tape nodes and
/// its backing byte arena). Missing keys or out-of-range indices yield an empty
/// DomView so chained lookups like `dom["a"][0]["b"]` are always safe.
class DomView {
 public:
  DomView() = default;

  [[nodiscard]] auto empty() const noexcept -> bool;

  explicit operator bool() const noexcept;

  [[nodiscard]] auto kind() const noexcept -> DomKind;

  template <DomKind... Ks>
    requires(sizeof...(Ks) > 0)
  [[nodiscard]] auto is() const noexcept -> bool;

  template <class T>
  [[nodiscard]] auto is() const noexcept -> bool;

  template <DomKind K>
  [[nodiscard]] auto as() const -> std::optional<DomKindValueT<K>>;

  template <class T>
  [[nodiscard]] auto as() const -> std::optional<T>;

  /// Element count for Array/Object, or 0 for other kinds.
  [[nodiscard]] auto size() const noexcept -> std::size_t;

  [[nodiscard]] auto at(std::size_t index) const noexcept
      -> std::optional<DomView>;

  [[nodiscard]] auto at(std::string_view key) const noexcept
      -> std::optional<DomView>;

  template <std::integral I>
    requires(!std::same_as<std::remove_cvref_t<I>, bool>)
  [[nodiscard]] auto operator[](I index) const noexcept -> DomView;

  [[nodiscard]] auto operator[](std::string_view key) const noexcept -> DomView;

  template <class Fn>
  void for_each_element(Fn&& fn) const;

  template <class Fn>
  void for_each_member(Fn&& fn) const;

  friend auto operator==(DomView a, DomView b) -> bool { return equal(a, b); }

  template <class W>
  friend auto hosq_encode_custom_value(DomView dom, W& writer) -> bool {
    return detail::encode_dom_value(dom, writer);
  }

 private:
  friend class Dom;
  friend class DomArrayView;
  friend class DomObjectView;
  friend class DomReader;
  friend struct detail::DomInternalAccess;

  DomView(std::span<const detail::DomNode> nodes,
          std::string_view arena) noexcept;

  [[nodiscard]] auto node() const noexcept -> const detail::DomNode&;

  [[nodiscard]] auto subview(std::size_t pos) const noexcept -> DomView;

  static auto equal(DomView a, DomView b) -> bool;

  std::span<const detail::DomNode> nodes_;
  std::string_view arena_;
};

/// Key/value member of a DOM object.
struct DomMember {
  std::string_view key;
  DomView value;

  [[nodiscard]] auto empty() const noexcept -> bool;

  explicit operator bool() const noexcept;

  friend auto operator==(const DomMember& a, const DomMember& b)
      -> bool = default;
};

/// Non-owning view over a DOM array. Supports indexed access and range-for.
class DomArrayView {
 public:
  class Iterator {
   public:
    using iterator_category = std::forward_iterator_tag;
    using iterator_concept = std::forward_iterator_tag;
    using difference_type = std::ptrdiff_t;
    using value_type = DomView;

    Iterator() = default;

    [[nodiscard]] auto operator*() const noexcept -> DomView;

    auto operator++() noexcept -> Iterator&;

    auto operator++(int) noexcept -> Iterator;

    friend auto operator==(const Iterator& a, const Iterator& b) noexcept
        -> bool {
      return a.nodes_.data() == b.nodes_.data() && a.pos_ == b.pos_;
    }

   private:
    friend class DomArrayView;

    Iterator(std::span<const detail::DomNode> nodes, std::string_view arena,
             std::size_t pos) noexcept;

    std::span<const detail::DomNode> nodes_;
    std::string_view arena_;
    std::size_t pos_ = 0;
  };

  DomArrayView() = default;

  [[nodiscard]] auto size() const noexcept -> std::size_t;

  [[nodiscard]] auto empty() const noexcept -> bool;

  [[nodiscard]] auto at(std::size_t index) const noexcept
      -> std::optional<DomView>;

  template <std::integral I>
    requires(!std::same_as<std::remove_cvref_t<I>, bool>)
  [[nodiscard]] auto operator[](I index) const noexcept -> DomView;

  [[nodiscard]] auto begin() const noexcept -> Iterator;

  [[nodiscard]] auto end() const noexcept -> Iterator;

  [[nodiscard]] auto view() const noexcept -> DomView;

  operator DomView() const noexcept;

 private:
  friend class DomView;

  DomArrayView(std::span<const detail::DomNode> nodes,
               std::string_view arena) noexcept;

  std::span<const detail::DomNode> nodes_;
  std::string_view arena_;
};

/// Non-owning view over a DOM object. Supports key lookup (`obj["k"]`),
/// positional member access (`obj[i]` -> `DomMember`), and range-for with
/// structured bindings (`for (auto [k, v] : obj)`).
class DomObjectView {
 public:
  class Iterator {
   public:
    using iterator_category = std::forward_iterator_tag;
    using iterator_concept = std::forward_iterator_tag;
    using difference_type = std::ptrdiff_t;
    using value_type = DomMember;

    Iterator() = default;

    [[nodiscard]] auto operator*() const noexcept -> DomMember;

    auto operator++() noexcept -> Iterator&;

    auto operator++(int) noexcept -> Iterator;

    friend auto operator==(const Iterator& a, const Iterator& b) noexcept
        -> bool {
      return a.nodes_.data() == b.nodes_.data() && a.pos_ == b.pos_;
    }

   private:
    friend class DomObjectView;

    Iterator(std::span<const detail::DomNode> nodes, std::string_view arena,
             std::size_t pos) noexcept;

    std::span<const detail::DomNode> nodes_;
    std::string_view arena_;
    std::size_t pos_ = 0;
  };

  DomObjectView() = default;

  [[nodiscard]] auto size() const noexcept -> std::size_t;

  [[nodiscard]] auto empty() const noexcept -> bool;

  [[nodiscard]] auto at(std::size_t index) const noexcept
      -> std::optional<DomMember>;

  [[nodiscard]] auto at(std::string_view key) const noexcept
      -> std::optional<DomView>;

  template <std::integral I>
    requires(!std::same_as<std::remove_cvref_t<I>, bool>)
  [[nodiscard]] auto operator[](I index) const noexcept -> DomMember;

  [[nodiscard]] auto operator[](std::string_view key) const noexcept -> DomView;

  [[nodiscard]] auto begin() const noexcept -> Iterator;

  [[nodiscard]] auto end() const noexcept -> Iterator;

  [[nodiscard]] auto view() const noexcept -> DomView;

  operator DomView() const noexcept;

 private:
  friend class DomView;

  DomObjectView(std::span<const detail::DomNode> nodes,
                std::string_view arena) noexcept;

  std::span<const detail::DomNode> nodes_;
  std::string_view arena_;
};

/// Format-independent owned DOM backed by an immutable preorder value tape.
/// Implicitly converts to a lightweight DomView for zero-copy traversal.
class Dom {
 public:
  Dom() = default;

  [[nodiscard]] auto view() const noexcept -> DomView;

  operator DomView() const noexcept;

  [[nodiscard]] auto empty() const noexcept -> bool;

  explicit operator bool() const noexcept;

  [[nodiscard]] auto kind() const noexcept -> DomKind;

  template <DomKind... Ks>
    requires(sizeof...(Ks) > 0)
  [[nodiscard]] auto is() const noexcept -> bool;

  template <class T>
  [[nodiscard]] auto is() const noexcept -> bool;

  template <DomKind K>
  [[nodiscard]] auto as() const -> std::optional<DomKindValueT<K>>;

  template <class T>
  [[nodiscard]] auto as() const -> std::optional<T>;

  /// Element count for Array/Object, or 0 for other kinds.
  [[nodiscard]] auto size() const noexcept -> std::size_t;

  [[nodiscard]] auto at(std::size_t index) const noexcept
      -> std::optional<DomView>;

  [[nodiscard]] auto at(std::string_view key) const noexcept
      -> std::optional<DomView>;

  template <std::integral I>
    requires(!std::same_as<std::remove_cvref_t<I>, bool>)
  [[nodiscard]] auto operator[](I index) const noexcept -> DomView;

  [[nodiscard]] auto operator[](std::string_view key) const noexcept -> DomView;

  template <class Fn>
  void for_each_element(Fn&& fn) const;

  template <class Fn>
  void for_each_member(Fn&& fn) const;

  friend auto operator==(const Dom& a, const Dom& b) -> bool {
    return a.view() == b.view();
  }

  friend auto operator==(const Dom& a, DomView b) -> bool {
    return a.view() == b;
  }

  template <class W>
  friend auto hosq_encode_custom_value(const Dom& dom, W& writer) -> bool {
    return detail::encode_dom_value(dom.view(), writer);
  }

 private:
  friend struct detail::DomInternalAccess;

  explicit Dom(std::shared_ptr<const detail::DomData> data) noexcept;

  std::shared_ptr<const detail::DomData> data_;
};

/// Reader that replays any hosq::DomView (or hosq::Dom) through standard HOSQ
/// pipelines.
class DomReader : public ReaderBase<DomReader> {
  struct Frame {
    std::uint32_t end = 0;
    bool is_object = false;
  };

 public:
  using input_type = DomView;

  struct state_type {
    std::span<const detail::DomNode> nodes;
    std::string_view arena;
    std::uint32_t next_idx = 0;
    std::uint32_t current_idx = std::numeric_limits<std::uint32_t>::max();
    bool started = false;
    bool finished = false;
    std::vector<Frame> frames;
    Token token{.offset = 0, .length = 0, .type = TokenType::End, .context = 0};
    mutable detail::ErrorInfo failure = detail::ErrorInfo::ok();

    struct Checkpoint {
      std::uint32_t next_idx = 0;
      std::uint32_t current_idx = 0;
      bool started = false;
      bool finished = false;
      std::vector<Frame> frames;
      Token token{};
    };

    [[nodiscard]] auto checkpoint() const -> Checkpoint;

    void rollback(Checkpoint c);
  };

  void reset(state_type& s, input_type in) const;

  auto next_token_impl(state_type& s) const -> bool;

  [[nodiscard]] auto current_token(const state_type& s) const -> const Token&;

  [[nodiscard]] auto input(const state_type& s) const -> BytesView;

  void report_error(const state_type& s, Error e) const;

  void clear_error(const state_type& s) const noexcept;

  [[nodiscard]] auto error(const state_type& s) const -> Error;

  auto read_string_source(const state_type& s, std::string_view& out) const
      -> bool;

  auto read_string(const state_type& s, std::string& out) const -> bool;

  auto read_bytes(const state_type& s, BytesValue& out) const -> bool;

  auto read_semantic(const state_type& s, SemanticNumber& out) const -> bool;

  auto read_semantic(const state_type& s, bool& out) const -> bool;

  auto read_semantic(const state_type& s, std::nullptr_t&) const -> bool;

  auto read_semantic(const state_type& s, InstantValue& out) const -> bool;

  auto read_semantic(const state_type& s, LocalDateValue& out) const -> bool;

  auto read_semantic(const state_type& s, LocalTimeValue& out) const -> bool;

  auto read_semantic(const state_type& s, LocalDateTimeValue& out) const -> bool;

  auto read_semantic(const state_type& s, OffsetDateTimeValue& out) const
      -> bool;

  auto read_semantic(const state_type& s, Decimal128Value& out) const -> bool;

  auto read_semantic(const state_type& s, ObjectIdValue& out) const -> bool;

  auto read_semantic(const state_type& s, BsonTimestampValue& out) const -> bool;

  auto read_semantic(const state_type& s, ExtensionValue& out) const -> bool;

 private:
  template <DomKind K, class T>
  auto read_pod_semantic(const state_type& s, T& out, std::string_view why) const
      -> bool;

  static auto current_node(const state_type& s) noexcept
      -> const detail::DomNode*;

  static auto context_for(DomKind kind) noexcept -> std::uint8_t;

  static auto emit_node(state_type& s, std::uint32_t idx) -> bool;
};

}  // namespace hosq

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::detail {

template <DomKind K>
consteval auto dom_kind_value_identity() {
  using enum DomKind;
  if constexpr (K == Null)
    return std::type_identity<std::nullptr_t>{};
  else if constexpr (K == Bool)
    return std::type_identity<bool>{};
  else if constexpr (K == Int64)
    return std::type_identity<std::int64_t>{};
  else if constexpr (K == Uint64)
    return std::type_identity<std::uint64_t>{};
  else if constexpr (K == Double)
    return std::type_identity<double>{};
  else if constexpr (K == String)
    return std::type_identity<std::string_view>{};
  else if constexpr (K == Binary)
    return std::type_identity<BytesValue>{};
  else if constexpr (K == Array)
    return std::type_identity<DomArrayView>{};
  else if constexpr (K == Object)
    return std::type_identity<DomObjectView>{};
  else if constexpr (K == Instant)
    return std::type_identity<InstantValue>{};
  else if constexpr (K == LocalDate)
    return std::type_identity<LocalDateValue>{};
  else if constexpr (K == LocalTime)
    return std::type_identity<LocalTimeValue>{};
  else if constexpr (K == LocalDateTime)
    return std::type_identity<LocalDateTimeValue>{};
  else if constexpr (K == OffsetDateTime)
    return std::type_identity<OffsetDateTimeValue>{};
  else if constexpr (K == Decimal128)
    return std::type_identity<Decimal128Value>{};
  else if constexpr (K == ObjectId)
    return std::type_identity<ObjectIdValue>{};
  else if constexpr (K == BsonTimestamp)
    return std::type_identity<BsonTimestampValue>{};
  else if constexpr (K == Extension)
    return std::type_identity<ExtensionValue>{};
}

}  // namespace hosq::detail

namespace hosq {

template <DomKind K>
struct DomKindValueType {
  using type = typename decltype(detail::dom_kind_value_identity<K>())::type;
};

}  // namespace hosq

namespace hosq::detail {

// Preorder tape node. Scalars have subtree_size == 1 and store inline bit
// patterns or an arena span. Containers store their element/member count and
// total subtree_size (1 + descendants) so any subtree span is self-contained
// and skipping a child is O(1).
struct DomNode {
  DomKind kind = DomKind::Null;
  std::uint8_t aux = 0;  // bool value, BytesValue::subtype, or Extension::type
  std::uint32_t subtree_size = 1;
  std::uint32_t count = 0;  // byte length or element/member count
  std::uint64_t payload = 0;
};

struct DomData {
  std::vector<DomNode> nodes;
  std::string arena;

  auto append_bytes(const void* ptr, std::size_t size) -> std::uint64_t;
};

template <class T>
auto dom_read_pod(std::string_view arena, std::uint64_t offset) noexcept -> T {
  T value{};
  std::memcpy(&value, arena.data() + offset, sizeof(T));
  return value;
}

inline auto dom_string_at(std::string_view arena, const DomNode& node) noexcept
    -> std::string_view {
  // The node records the range written to the arena by append_bytes().
  return arena.substr(static_cast<std::size_t>(node.payload), node.count);
}

struct DomInternalAccess {
  static auto make(std::shared_ptr<const DomData> data) -> Dom;

  static auto nodes(DomView view) noexcept -> std::span<const DomNode>;

  static auto arena(DomView view) noexcept -> std::string_view;
};

template <class W>
auto encode_dom_node(DomView view, W& writer) -> bool;

template <class W>
auto encode_dom_value(DomView dom, W& writer) -> bool;

inline auto DomData::append_bytes(const void* ptr, std::size_t size)
    -> std::uint64_t {
  const auto offset = static_cast<std::uint64_t>(arena.size());
  if (size != 0) arena.append(static_cast<const char*>(ptr), size);
  return offset;
}

}  // namespace hosq::detail

namespace hosq {

inline auto DomMember::empty() const noexcept -> bool { return value.empty(); }

inline DomMember::operator bool() const noexcept { return !empty(); }

inline DomView::DomView(std::span<const detail::DomNode> nodes,
                        std::string_view arena) noexcept
    : nodes_(nodes), arena_(arena) {}

inline auto DomView::empty() const noexcept -> bool { return nodes_.empty(); }

inline DomView::operator bool() const noexcept { return !empty(); }

inline auto DomView::kind() const noexcept -> DomKind {
  return empty() ? DomKind::Null : node().kind;
}

template <DomKind... Ks>
  requires(sizeof...(Ks) > 0)
auto DomView::is() const noexcept -> bool {
  if (empty()) return false;
  const auto k = node().kind;
  return ((k == Ks) || ...);
}

template <class T>
auto DomView::is() const noexcept -> bool {
  if (empty()) return false;
  using U = std::remove_cvref_t<T>;
  const auto k = node().kind;
  if constexpr (std::same_as<U, std::nullptr_t>) {
    return k == DomKind::Null;
  } else if constexpr (std::same_as<U, bool>) {
    return k == DomKind::Bool;
  } else if constexpr (std::integral<U>) {
    if (k == DomKind::Int64) {
      const auto v = std::bit_cast<std::int64_t>(node().payload);
      if constexpr (std::signed_integral<U>) {
        return v >= std::numeric_limits<U>::min() &&
               v <= std::numeric_limits<U>::max();
      } else {
        return v >= 0 &&
               static_cast<std::uint64_t>(v) <= std::numeric_limits<U>::max();
      }
    }
    if (k == DomKind::Uint64) {
      const auto v = node().payload;
      if constexpr (std::signed_integral<U>) {
        return v <= static_cast<std::uint64_t>(std::numeric_limits<U>::max());
      } else {
        return v <= std::numeric_limits<U>::max();
      }
    }
    return false;
  } else if constexpr (std::floating_point<U>) {
    return k == DomKind::Double;
  } else if constexpr (std::same_as<U, std::string_view> ||
                       std::same_as<U, std::string>) {
    return k == DomKind::String;
  } else if constexpr (std::same_as<U, BytesValue>) {
    return k == DomKind::Binary;
  } else if constexpr (std::same_as<U, DomArrayView>) {
    return k == DomKind::Array;
  } else if constexpr (std::same_as<U, DomObjectView>) {
    return k == DomKind::Object;
  } else if constexpr (std::same_as<U, InstantValue>) {
    return k == DomKind::Instant;
  } else if constexpr (std::same_as<U, LocalDateValue>) {
    return k == DomKind::LocalDate;
  } else if constexpr (std::same_as<U, LocalTimeValue>) {
    return k == DomKind::LocalTime;
  } else if constexpr (std::same_as<U, LocalDateTimeValue>) {
    return k == DomKind::LocalDateTime;
  } else if constexpr (std::same_as<U, OffsetDateTimeValue>) {
    return k == DomKind::OffsetDateTime;
  } else if constexpr (std::same_as<U, Decimal128Value>) {
    return k == DomKind::Decimal128;
  } else if constexpr (std::same_as<U, ObjectIdValue>) {
    return k == DomKind::ObjectId;
  } else if constexpr (std::same_as<U, BsonTimestampValue>) {
    return k == DomKind::BsonTimestamp;
  } else if constexpr (std::same_as<U, ExtensionValue>) {
    return k == DomKind::Extension;
  } else {
    return false;
  }
}

template <DomKind K>
auto DomView::as() const -> std::optional<DomKindValueT<K>> {
  if (!is<K>()) return std::nullopt;
  return as<DomKindValueT<K>>();
}

template <class T>
auto DomView::as() const -> std::optional<T> {
  if (empty()) return std::nullopt;
  const auto& n = node();
  if constexpr (std::same_as<T, std::nullptr_t>) {
    if (n.kind != DomKind::Null) return std::nullopt;
    return nullptr;
  } else if constexpr (std::same_as<T, bool>) {
    if (n.kind != DomKind::Bool) return std::nullopt;
    return n.aux != 0;
  } else if constexpr (std::integral<T>) {
    if (n.kind == DomKind::Int64) {
      const auto v = std::bit_cast<std::int64_t>(n.payload);
      if constexpr (std::signed_integral<T>) {
        if (v < std::numeric_limits<T>::min() ||
            v > std::numeric_limits<T>::max()) {
          return std::nullopt;
        }
        return static_cast<T>(v);
      } else {
        if (v < 0 ||
            static_cast<std::uint64_t>(v) > std::numeric_limits<T>::max()) {
          return std::nullopt;
        }
        return static_cast<T>(v);
      }
    }
    if (n.kind == DomKind::Uint64) {
      const auto v = n.payload;
      if constexpr (std::signed_integral<T>) {
        if (v > static_cast<std::uint64_t>(std::numeric_limits<T>::max()))
          return std::nullopt;
        return static_cast<T>(v);
      } else {
        if (v > std::numeric_limits<T>::max()) return std::nullopt;
        return static_cast<T>(v);
      }
    }
    return std::nullopt;
  } else if constexpr (std::floating_point<T>) {
    if (n.kind != DomKind::Double) return std::nullopt;
    return static_cast<T>(std::bit_cast<double>(n.payload));
  } else if constexpr (std::same_as<T, std::string_view>) {
    if (n.kind != DomKind::String) return std::nullopt;
    return detail::dom_string_at(arena_, n);
  } else if constexpr (std::same_as<T, std::string>) {
    if (n.kind != DomKind::String) return std::nullopt;
    return std::string(detail::dom_string_at(arena_, n));
  } else if constexpr (std::same_as<T, BytesValue>) {
    if (n.kind != DomKind::Binary) return std::nullopt;
    BytesValue out;
    out.subtype = n.aux;
    out.value.resize(n.count);
    if (n.count != 0)
      std::memcpy(out.value.data(), arena_.data() + n.payload, n.count);
    return out;
  } else if constexpr (std::same_as<T, DomArrayView>) {
    if (n.kind != DomKind::Array) return std::nullopt;
    return DomArrayView(nodes_, arena_);
  } else if constexpr (std::same_as<T, DomObjectView>) {
    if (n.kind != DomKind::Object) return std::nullopt;
    return DomObjectView(nodes_, arena_);
  } else if constexpr (std::same_as<T, InstantValue>) {
    if (n.kind != DomKind::Instant) return std::nullopt;
    return detail::dom_read_pod<InstantValue>(arena_, n.payload);
  } else if constexpr (std::same_as<T, LocalDateValue>) {
    if (n.kind != DomKind::LocalDate) return std::nullopt;
    return detail::dom_read_pod<LocalDateValue>(arena_, n.payload);
  } else if constexpr (std::same_as<T, LocalTimeValue>) {
    if (n.kind != DomKind::LocalTime) return std::nullopt;
    return detail::dom_read_pod<LocalTimeValue>(arena_, n.payload);
  } else if constexpr (std::same_as<T, LocalDateTimeValue>) {
    if (n.kind != DomKind::LocalDateTime) return std::nullopt;
    return detail::dom_read_pod<LocalDateTimeValue>(arena_, n.payload);
  } else if constexpr (std::same_as<T, OffsetDateTimeValue>) {
    if (n.kind != DomKind::OffsetDateTime) return std::nullopt;
    return detail::dom_read_pod<OffsetDateTimeValue>(arena_, n.payload);
  } else if constexpr (std::same_as<T, Decimal128Value>) {
    if (n.kind != DomKind::Decimal128) return std::nullopt;
    return detail::dom_read_pod<Decimal128Value>(arena_, n.payload);
  } else if constexpr (std::same_as<T, ObjectIdValue>) {
    if (n.kind != DomKind::ObjectId) return std::nullopt;
    return detail::dom_read_pod<ObjectIdValue>(arena_, n.payload);
  } else if constexpr (std::same_as<T, BsonTimestampValue>) {
    if (n.kind != DomKind::BsonTimestamp) return std::nullopt;
    return detail::dom_read_pod<BsonTimestampValue>(arena_, n.payload);
  } else if constexpr (std::same_as<T, ExtensionValue>) {
    if (n.kind != DomKind::Extension) return std::nullopt;
    ExtensionValue out;
    out.type = std::bit_cast<std::int8_t>(n.aux);
    out.payload.resize(n.count);
    if (n.count != 0)
      std::memcpy(out.payload.data(), arena_.data() + n.payload, n.count);
    return out;
  } else {
    return std::nullopt;
  }
}

inline auto DomView::size() const noexcept -> std::size_t {
  if (empty()) return 0;
  const auto k = node().kind;
  if (k == DomKind::Array || k == DomKind::Object) return node().count;
  return 0;
}

inline auto DomView::at(std::size_t index) const noexcept
    -> std::optional<DomView> {
  if (const auto arr = as<DomArrayView>()) return arr->at(index);
  return std::nullopt;
}

inline auto DomView::at(std::string_view key) const noexcept
    -> std::optional<DomView> {
  if (const auto obj = as<DomObjectView>()) return obj->at(key);
  return std::nullopt;
}

template <std::integral I>
  requires(!std::same_as<std::remove_cvref_t<I>, bool>)
auto DomView::operator[](I index) const noexcept -> DomView {
  if constexpr (std::signed_integral<I>) {
    if (index < 0) return {};
  }
  if (const auto elem = at(static_cast<std::size_t>(index))) return *elem;
  return {};
}

inline auto DomView::operator[](std::string_view key) const noexcept -> DomView {
  if (const auto val = at(key)) return *val;
  return {};
}

template <class Fn>
// Each invocation uses the same callback as an lvalue.
// NOLINTNEXTLINE(cppcoreguidelines-missing-std-forward)
void DomView::for_each_element(Fn&& fn) const {
  if (const auto arr = as<DomArrayView>()) {
    for (const auto elem : *arr) fn(elem);
  }
}

template <class Fn>
// Each invocation uses the same callback as an lvalue.
// NOLINTNEXTLINE(cppcoreguidelines-missing-std-forward)
void DomView::for_each_member(Fn&& fn) const {
  if (const auto obj = as<DomObjectView>()) {
    for (const auto [key, val] : *obj) fn(key, val);
  }
}

inline auto DomView::node() const noexcept -> const detail::DomNode& {
  return nodes_[0];
}

inline auto DomView::subview(std::size_t pos) const noexcept -> DomView {
  return {nodes_.subspan(pos, nodes_[pos].subtree_size), arena_};
}

inline auto DomView::equal(DomView a, DomView b) -> bool {
  if (a.empty() != b.empty()) return false;
  if (a.empty()) return true;
  const auto& na = a.node();
  const auto& nb = b.node();
  if (na.kind != nb.kind) return false;
  switch (na.kind) {
    case DomKind::Null:
      return true;
    case DomKind::Bool:
      return na.aux == nb.aux;
    case DomKind::Int64:
    case DomKind::Uint64:
      return na.payload == nb.payload;
    case DomKind::Double:
      return std::bit_cast<double>(na.payload) ==
             std::bit_cast<double>(nb.payload);
    case DomKind::String:
      return detail::dom_string_at(a.arena_, na) ==
             detail::dom_string_at(b.arena_, nb);
    case DomKind::Binary:
    case DomKind::Extension:
      return na.aux == nb.aux && detail::dom_string_at(a.arena_, na) ==
                                     detail::dom_string_at(b.arena_, nb);
    case DomKind::Instant:
      return detail::dom_read_pod<InstantValue>(a.arena_, na.payload) ==
             detail::dom_read_pod<InstantValue>(b.arena_, nb.payload);
    case DomKind::LocalDate:
      return detail::dom_read_pod<LocalDateValue>(a.arena_, na.payload) ==
             detail::dom_read_pod<LocalDateValue>(b.arena_, nb.payload);
    case DomKind::LocalTime:
      return detail::dom_read_pod<LocalTimeValue>(a.arena_, na.payload) ==
             detail::dom_read_pod<LocalTimeValue>(b.arena_, nb.payload);
    case DomKind::LocalDateTime:
      return detail::dom_read_pod<LocalDateTimeValue>(a.arena_, na.payload) ==
             detail::dom_read_pod<LocalDateTimeValue>(b.arena_, nb.payload);
    case DomKind::OffsetDateTime:
      return detail::dom_read_pod<OffsetDateTimeValue>(a.arena_, na.payload) ==
             detail::dom_read_pod<OffsetDateTimeValue>(b.arena_, nb.payload);
    case DomKind::Decimal128:
      return detail::dom_read_pod<Decimal128Value>(a.arena_, na.payload) ==
             detail::dom_read_pod<Decimal128Value>(b.arena_, nb.payload);
    case DomKind::ObjectId:
      return detail::dom_read_pod<ObjectIdValue>(a.arena_, na.payload) ==
             detail::dom_read_pod<ObjectIdValue>(b.arena_, nb.payload);
    case DomKind::BsonTimestamp:
      return detail::dom_read_pod<BsonTimestampValue>(a.arena_, na.payload) ==
             detail::dom_read_pod<BsonTimestampValue>(b.arena_, nb.payload);
    case DomKind::Array: {
      if (na.count != nb.count) return false;
      std::size_t ca = 1;
      std::size_t cb = 1;
      while (ca < a.nodes_.size() && cb < b.nodes_.size()) {
        if (!equal(a.subview(ca), b.subview(cb))) return false;
        ca += a.nodes_[ca].subtree_size;
        cb += b.nodes_[cb].subtree_size;
      }
      return ca == a.nodes_.size() && cb == b.nodes_.size();
    }
    case DomKind::Object: {
      if (na.count != nb.count) return false;
      // Fast path: identical member order.
      std::size_t ca = 1;
      std::size_t cb = 1;
      bool same_order = true;
      while (ca < a.nodes_.size() && cb < b.nodes_.size()) {
        const auto& ka = a.nodes_[ca];
        const auto& kb = b.nodes_[cb];
        if (detail::dom_string_at(a.arena_, ka) !=
            detail::dom_string_at(b.arena_, kb)) {
          same_order = false;
          break;
        }
        const std::size_t va = ca + ka.subtree_size;
        const std::size_t vb = cb + kb.subtree_size;
        if (!equal(a.subview(va), b.subview(vb))) return false;
        ca = va + a.nodes_[va].subtree_size;
        cb = vb + b.nodes_[vb].subtree_size;
      }
      if (same_order) return ca == a.nodes_.size() && cb == b.nodes_.size();
      // Fallback: order-independent member matching.
      std::vector<bool> matched(nb.count, false);
      for (std::size_t pa = 1; pa < a.nodes_.size();) {
        const auto& ka = a.nodes_[pa];
        const auto key_a = detail::dom_string_at(a.arena_, ka);
        const std::size_t va = pa + ka.subtree_size;
        const auto val_a = a.subview(va);
        bool found = false;
        std::size_t idx_b = 0;
        for (std::size_t pb = 1; pb < b.nodes_.size(); ++idx_b) {
          const auto& kb = b.nodes_[pb];
          const std::size_t vb = pb + kb.subtree_size;
          if (!matched[idx_b] && detail::dom_string_at(b.arena_, kb) == key_a &&
              equal(val_a, b.subview(vb))) {
            matched[idx_b] = true;
            found = true;
            break;
          }
          pb = vb + b.nodes_[vb].subtree_size;
        }
        if (!found) return false;
        pa = va + a.nodes_[va].subtree_size;
      }
      return true;
    }
  }
  return false;
}

inline DomArrayView::Iterator::Iterator(std::span<const detail::DomNode> nodes,
                                        std::string_view arena,
                                        std::size_t pos) noexcept
    : nodes_(nodes), arena_(arena), pos_(pos) {}

inline auto DomArrayView::Iterator::operator*() const noexcept -> DomView {
  return {nodes_.subspan(pos_, nodes_[pos_].subtree_size), arena_};
}

inline auto DomArrayView::Iterator::operator++() noexcept -> Iterator& {
  pos_ += nodes_[pos_].subtree_size;
  return *this;
}

inline auto DomArrayView::Iterator::operator++(int) noexcept -> Iterator {
  auto copy = *this;
  ++(*this);
  return copy;
}

inline DomArrayView::DomArrayView(std::span<const detail::DomNode> nodes,
                                  std::string_view arena) noexcept
    : nodes_(nodes), arena_(arena) {}

inline auto DomArrayView::size() const noexcept -> std::size_t {
  return nodes_.empty() ? 0 : nodes_[0].count;
}

inline auto DomArrayView::empty() const noexcept -> bool { return size() == 0; }

inline auto DomArrayView::at(std::size_t index) const noexcept
    -> std::optional<DomView> {
  if (nodes_.empty() || index >= nodes_[0].count) return std::nullopt;
  std::size_t pos = 1;
  for (std::size_t i = 0; i < index; ++i) pos += nodes_[pos].subtree_size;
  return DomView(nodes_.subspan(pos, nodes_[pos].subtree_size), arena_);
}

template <std::integral I>
  requires(!std::same_as<std::remove_cvref_t<I>, bool>)
auto DomArrayView::operator[](I index) const noexcept -> DomView {
  if constexpr (std::signed_integral<I>) {
    if (index < 0) return {};
  }
  if (const auto elem = at(static_cast<std::size_t>(index))) return *elem;
  return {};
}

inline auto DomArrayView::begin() const noexcept -> Iterator {
  const std::size_t start = nodes_.size() > 1 ? 1 : nodes_.size();
  return {nodes_, arena_, start};
}

inline auto DomArrayView::end() const noexcept -> Iterator {
  return {nodes_, arena_, nodes_.size()};
}

inline auto DomArrayView::view() const noexcept -> DomView {
  return {nodes_, arena_};
}

inline DomArrayView::operator DomView() const noexcept { return view(); }

inline DomObjectView::Iterator::Iterator(std::span<const detail::DomNode> nodes,
                                         std::string_view arena,
                                         std::size_t pos) noexcept
    : nodes_(nodes), arena_(arena), pos_(pos) {}

inline auto DomObjectView::Iterator::operator*() const noexcept -> DomMember {
  const auto& key_node = nodes_[pos_];
  const std::size_t val_pos = pos_ + key_node.subtree_size;
  return {.key = detail::dom_string_at(arena_, key_node),
          .value = DomView(nodes_.subspan(val_pos, nodes_[val_pos].subtree_size),
                           arena_)};
}

inline auto DomObjectView::Iterator::operator++() noexcept -> Iterator& {
  const std::size_t val_pos = pos_ + nodes_[pos_].subtree_size;
  pos_ = val_pos + nodes_[val_pos].subtree_size;
  return *this;
}

inline auto DomObjectView::Iterator::operator++(int) noexcept -> Iterator {
  auto copy = *this;
  ++(*this);
  return copy;
}

inline DomObjectView::DomObjectView(std::span<const detail::DomNode> nodes,
                                    std::string_view arena) noexcept
    : nodes_(nodes), arena_(arena) {}

inline auto DomObjectView::size() const noexcept -> std::size_t {
  return nodes_.empty() ? 0 : nodes_[0].count;
}

inline auto DomObjectView::empty() const noexcept -> bool { return size() == 0; }

inline auto DomObjectView::at(std::size_t index) const noexcept
    -> std::optional<DomMember> {
  if (nodes_.empty() || index >= nodes_[0].count) return std::nullopt;
  std::size_t pos = 1;
  for (std::size_t i = 0; i < index; ++i) {
    const std::size_t val_pos = pos + nodes_[pos].subtree_size;
    pos = val_pos + nodes_[val_pos].subtree_size;
  }
  const auto& key_node = nodes_[pos];
  const std::size_t val_pos = pos + key_node.subtree_size;
  return DomMember{
      .key = detail::dom_string_at(arena_, key_node),
      .value = DomView(nodes_.subspan(val_pos, nodes_[val_pos].subtree_size),
                       arena_)};
}

inline auto DomObjectView::at(std::string_view key) const noexcept
    -> std::optional<DomView> {
  if (nodes_.empty()) return std::nullopt;
  std::size_t pos = 1;
  while (pos < nodes_.size()) {
    const auto& key_node = nodes_[pos];
    const std::size_t val_pos = pos + key_node.subtree_size;
    if (detail::dom_string_at(arena_, key_node) == key) {
      return DomView(nodes_.subspan(val_pos, nodes_[val_pos].subtree_size),
                     arena_);
    }
    pos = val_pos + nodes_[val_pos].subtree_size;
  }
  return std::nullopt;
}

template <std::integral I>
  requires(!std::same_as<std::remove_cvref_t<I>, bool>)
auto DomObjectView::operator[](I index) const noexcept -> DomMember {
  if constexpr (std::signed_integral<I>) {
    if (index < 0) return {};
  }
  if (const auto member = at(static_cast<std::size_t>(index))) return *member;
  return {};
}

inline auto DomObjectView::operator[](std::string_view key) const noexcept
    -> DomView {
  if (const auto val = at(key)) return *val;
  return {};
}

inline auto DomObjectView::begin() const noexcept -> Iterator {
  const std::size_t start = nodes_.size() > 1 ? 1 : nodes_.size();
  return {nodes_, arena_, start};
}

inline auto DomObjectView::end() const noexcept -> Iterator {
  return {nodes_, arena_, nodes_.size()};
}

inline auto DomObjectView::view() const noexcept -> DomView {
  return {nodes_, arena_};
}

inline DomObjectView::operator DomView() const noexcept { return view(); }

inline Dom::Dom(std::shared_ptr<const detail::DomData> data) noexcept
    : data_(std::move(data)) {}

inline auto Dom::view() const noexcept -> DomView {
  if (!data_ || data_->nodes.empty()) return {};
  return {data_->nodes, data_->arena};
}

inline Dom::operator DomView() const noexcept { return view(); }

inline auto Dom::empty() const noexcept -> bool { return view().empty(); }

inline Dom::operator bool() const noexcept { return !empty(); }

inline auto Dom::kind() const noexcept -> DomKind { return view().kind(); }

template <DomKind... Ks>
  requires(sizeof...(Ks) > 0)
auto Dom::is() const noexcept -> bool {
  return view().is<Ks...>();
}

template <class T>
auto Dom::is() const noexcept -> bool {
  return view().is<T>();
}

template <DomKind K>
auto Dom::as() const -> std::optional<DomKindValueT<K>> {
  return view().as<K>();
}

template <class T>
auto Dom::as() const -> std::optional<T> {
  return view().as<T>();
}

inline auto Dom::size() const noexcept -> std::size_t { return view().size(); }

inline auto Dom::at(std::size_t index) const noexcept -> std::optional<DomView> {
  return view().at(index);
}

inline auto Dom::at(std::string_view key) const noexcept
    -> std::optional<DomView> {
  return view().at(key);
}

template <std::integral I>
  requires(!std::same_as<std::remove_cvref_t<I>, bool>)
auto Dom::operator[](I index) const noexcept -> DomView {
  return view()[index];
}

inline auto Dom::operator[](std::string_view key) const noexcept -> DomView {
  return view()[key];
}

template <class Fn>
void Dom::for_each_element(Fn&& fn) const {
  view().for_each_element(std::forward<Fn>(fn));
}

template <class Fn>
void Dom::for_each_member(Fn&& fn) const {
  view().for_each_member(std::forward<Fn>(fn));
}

}  // namespace hosq

namespace hosq::detail {

inline auto DomInternalAccess::make(std::shared_ptr<const DomData> data) -> Dom {
  return Dom(std::move(data));
}

inline auto DomInternalAccess::nodes(DomView view) noexcept
    -> std::span<const DomNode> {
  return view.nodes_;
}

inline auto DomInternalAccess::arena(DomView view) noexcept -> std::string_view {
  return view.arena_;
}

}  // namespace hosq::detail

namespace hosq {

inline auto DomReader::state_type::checkpoint() const -> Checkpoint {
  return {.next_idx = next_idx,
          .current_idx = current_idx,
          .started = started,
          .finished = finished,
          .frames = frames,
          .token = token};
}

inline void DomReader::state_type::rollback(Checkpoint c) {
  next_idx = c.next_idx;
  current_idx = c.current_idx;
  started = c.started;
  finished = c.finished;
  frames = std::move(c.frames);
  token = c.token;
}

inline void DomReader::reset(state_type& s, input_type in) const {
  s = {};
  if (in.empty()) return;
  s.nodes = in.nodes_;
  s.arena = in.arena_;
  s.next_idx = 0;
}

inline auto DomReader::next_token_impl(state_type& s) const -> bool {
  if (s.failure) return false;
  if (s.nodes.empty()) {
    s.failure = {.code = ErrorCode::invalid_state,
                 .offset = 0,
                 .detail = "DOM has no value"};
    s.token = {.offset = 0, .length = 0, .type = TokenType::Error, .context = 0};
    return false;
  }
  if (s.finished) {
    s.token = {.offset = 0, .length = 0, .type = TokenType::End, .context = 0};
    return true;
  }
  if (!s.started) {
    s.started = true;
    return emit_node(s, 0);
  }
  while (!s.frames.empty()) {
    const auto frame = s.frames.back();
    if (s.next_idx == frame.end) {
      s.frames.pop_back();
      s.current_idx = std::numeric_limits<std::uint32_t>::max();
      s.token = {
          .offset = 0,
          .length = 0,
          .type = frame.is_object ? TokenType::ObjectEnd : TokenType::ArrayEnd,
          .context = 0};
      return true;
    }
    return emit_node(s, s.next_idx);
  }
  s.finished = true;
  s.current_idx = std::numeric_limits<std::uint32_t>::max();
  s.token = {.offset = 0, .length = 0, .type = TokenType::End, .context = 0};
  return true;
}

inline auto DomReader::current_token(const state_type& s) const -> const Token& {
  return s.token;
}

inline auto DomReader::input(const state_type& s) const -> BytesView {
  if (s.nodes.empty()) return BytesView{nullptr, 0};
  return BytesView::from_string_view(s.arena);
}

inline void DomReader::report_error(const state_type& s, Error e) const {
  if (s.failure.is_ok()) s.failure = e;
}

inline void DomReader::clear_error(const state_type& s) const noexcept {
  s.failure = detail::ErrorInfo::ok();
}

inline auto DomReader::error(const state_type& s) const -> Error {
  return static_cast<Error>(s.failure);
}

inline auto DomReader::read_string_source(const state_type& s,
                                          std::string_view& out) const -> bool {
  out = {};
  const auto* n = current_node(s);
  if (!n || n->kind != DomKind::String) {
    report_error(s, {.code = ErrorCode::type_mismatch,
                     .offset = s.token.offset,
                     .detail = "expected DOM string"});
    return false;
  }
  out = detail::dom_string_at(s.arena, *n);
  return true;
}

inline auto DomReader::read_string(const state_type& s, std::string& out) const
    -> bool {
  std::string_view sv;
  if (!read_string_source(s, sv)) return false;
  out.assign(sv);
  return true;
}

inline auto DomReader::read_bytes(const state_type& s, BytesValue& out) const
    -> bool {
  out = {};
  const auto* n = current_node(s);
  if (!n || n->kind != DomKind::Binary) {
    report_error(s, {.code = ErrorCode::type_mismatch,
                     .offset = s.token.offset,
                     .detail = "expected DOM binary"});
    return false;
  }
  out.subtype = n->aux;
  out.value.resize(n->count);
  if (n->count != 0)
    std::memcpy(out.value.data(), s.arena.data() + n->payload, n->count);
  return true;
}

inline auto DomReader::read_semantic(const state_type& s,
                                     SemanticNumber& out) const -> bool {
  const auto* n = current_node(s);
  if (!n) {
    report_error(s, {.code = ErrorCode::type_mismatch,
                     .offset = s.token.offset,
                     .detail = "expected DOM number"});
    return false;
  }
  if (n->kind == DomKind::Int64) {
    out.value = std::bit_cast<std::int64_t>(n->payload);
    out.negative_integer = false;
    return true;
  }
  if (n->kind == DomKind::Uint64) {
    out.value = n->payload;
    out.negative_integer = false;
    return true;
  }
  if (n->kind == DomKind::Double) {
    out.value = std::bit_cast<double>(n->payload);
    out.negative_integer = false;
    return true;
  }
  report_error(s, {.code = ErrorCode::type_mismatch,
                   .offset = s.token.offset,
                   .detail = "expected DOM number"});
  return false;
}

inline auto DomReader::read_semantic(const state_type& s, bool& out) const
    -> bool {
  const auto* n = current_node(s);
  if (!n || n->kind != DomKind::Bool) {
    report_error(s, {.code = ErrorCode::type_mismatch,
                     .offset = s.token.offset,
                     .detail = "expected DOM boolean"});
    return false;
  }
  out = n->aux != 0;
  return true;
}

inline auto DomReader::read_semantic(const state_type& s, std::nullptr_t&) const
    -> bool {
  const auto* n = current_node(s);
  if (!n || n->kind != DomKind::Null) {
    report_error(s, {.code = ErrorCode::type_mismatch,
                     .offset = s.token.offset,
                     .detail = "expected DOM null"});
    return false;
  }
  return true;
}

inline auto DomReader::read_semantic(const state_type& s,
                                     InstantValue& out) const -> bool {
  return read_pod_semantic<DomKind::Instant>(s, out, "expected DOM instant");
}

inline auto DomReader::read_semantic(const state_type& s,
                                     LocalDateValue& out) const -> bool {
  return read_pod_semantic<DomKind::LocalDate>(s, out,
                                               "expected DOM local date");
}

inline auto DomReader::read_semantic(const state_type& s,
                                     LocalTimeValue& out) const -> bool {
  return read_pod_semantic<DomKind::LocalTime>(s, out,
                                               "expected DOM local time");
}

inline auto DomReader::read_semantic(const state_type& s,
                                     LocalDateTimeValue& out) const -> bool {
  return read_pod_semantic<DomKind::LocalDateTime>(
      s, out, "expected DOM local datetime");
}

inline auto DomReader::read_semantic(const state_type& s,
                                     OffsetDateTimeValue& out) const -> bool {
  return read_pod_semantic<DomKind::OffsetDateTime>(
      s, out, "expected DOM offset datetime");
}

inline auto DomReader::read_semantic(const state_type& s,
                                     Decimal128Value& out) const -> bool {
  return read_pod_semantic<DomKind::Decimal128>(s, out,
                                                "expected DOM decimal128");
}

inline auto DomReader::read_semantic(const state_type& s,
                                     ObjectIdValue& out) const -> bool {
  return read_pod_semantic<DomKind::ObjectId>(s, out, "expected DOM object id");
}

inline auto DomReader::read_semantic(const state_type& s,
                                     BsonTimestampValue& out) const -> bool {
  return read_pod_semantic<DomKind::BsonTimestamp>(
      s, out, "expected DOM BSON timestamp");
}

inline auto DomReader::read_semantic(const state_type& s,
                                     ExtensionValue& out) const -> bool {
  out = {};
  const auto* n = current_node(s);
  if (!n || n->kind != DomKind::Extension) {
    report_error(s, {.code = ErrorCode::type_mismatch,
                     .offset = s.token.offset,
                     .detail = "expected DOM extension"});
    return false;
  }
  out.type = std::bit_cast<std::int8_t>(n->aux);
  out.payload.resize(n->count);
  if (n->count != 0)
    std::memcpy(out.payload.data(), s.arena.data() + n->payload, n->count);
  return true;
}

template <DomKind K, class T>
auto DomReader::read_pod_semantic(const state_type& s, T& out,
                                  std::string_view why) const -> bool {
  const auto* n = current_node(s);
  if (!n || n->kind != K) {
    report_error(s, {.code = ErrorCode::type_mismatch,
                     .offset = s.token.offset,
                     .detail = why});
    return false;
  }
  out = detail::dom_read_pod<T>(s.arena, n->payload);
  return true;
}

inline auto DomReader::current_node(const state_type& s) noexcept
    -> const detail::DomNode* {
  if (s.failure || s.current_idx >= s.nodes.size()) return nullptr;
  return &s.nodes[s.current_idx];
}

inline auto DomReader::context_for(DomKind kind) noexcept -> std::uint8_t {
  using C = detail::NativeContext;
  switch (kind) {
    case DomKind::Null:
      return static_cast<std::uint8_t>(C::null);
    case DomKind::Bool:
      return static_cast<std::uint8_t>(C::boolean);
    case DomKind::Int64:
    case DomKind::Uint64:
    case DomKind::Double:
      return static_cast<std::uint8_t>(C::number);
    case DomKind::String:
      return static_cast<std::uint8_t>(C::string);
    case DomKind::Binary:
      return static_cast<std::uint8_t>(C::binary);
    case DomKind::Instant:
    case DomKind::LocalDate:
    case DomKind::LocalTime:
    case DomKind::LocalDateTime:
    case DomKind::OffsetDateTime:
      return static_cast<std::uint8_t>(C::datetime);
    case DomKind::Decimal128:
    case DomKind::ObjectId:
    case DomKind::BsonTimestamp:
    case DomKind::Extension:
      return static_cast<std::uint8_t>(C::extension);
    case DomKind::Array:
    case DomKind::Object:
      return static_cast<std::uint8_t>(C::none);
  }
  return static_cast<std::uint8_t>(C::none);
}

inline auto DomReader::emit_node(state_type& s, std::uint32_t idx) -> bool {
  const auto& n = s.nodes[idx];
  s.current_idx = idx;
  if (n.kind == DomKind::Object) {
    s.frames.push_back({.end = idx + n.subtree_size, .is_object = true});
    s.next_idx = idx + 1;
    s.token = {.offset = idx,
               .length = 0,
               .type = TokenType::ObjectBegin,
               .context = 0};
    return true;
  }
  if (n.kind == DomKind::Array) {
    s.frames.push_back({.end = idx + n.subtree_size, .is_object = false});
    s.next_idx = idx + 1;
    s.token = {
        .offset = idx, .length = 0, .type = TokenType::ArrayBegin, .context = 0};
    return true;
  }
  s.next_idx = idx + n.subtree_size;
  const auto offset = (n.kind == DomKind::String || n.kind == DomKind::Binary)
                          ? static_cast<std::size_t>(n.payload)
                          : static_cast<std::size_t>(idx);
  const auto len = (n.kind == DomKind::String || n.kind == DomKind::Binary)
                       ? static_cast<std::size_t>(n.count)
                       : std::size_t{0};
  s.token = {.offset = offset,
             .length = len,
             .type = TokenType::Scalar,
             .context = context_for(n.kind)};
  return true;
}

}  // namespace hosq

namespace hosq::detail {

template <class W>
auto encode_dom_node(DomView view, W& writer) -> bool {
  if (writer_error(writer)) return false;
  if (view.empty())
    return encode_error(writer, ErrorCode::invalid_state,
                        "DOM has no value to encode");
  const auto nodes = DomInternalAccess::nodes(view);
  const auto arena = DomInternalAccess::arena(view);
  const auto& n = nodes[0];
  switch (n.kind) {
    case DomKind::Null:
      return encode_native_value(nullptr, writer);
    case DomKind::Bool:
      return encode_native_value(n.aux != 0, writer);
    case DomKind::Int64:
      return encode_native_value(std::bit_cast<std::int64_t>(n.payload), writer);
    case DomKind::Uint64:
      return encode_native_value(n.payload, writer);
    case DomKind::Double:
      return encode_native_value(std::bit_cast<double>(n.payload), writer);
    case DomKind::String:
      return encode_native_value(dom_string_at(arena, n), writer);
    case DomKind::Binary: {
      BytesValue bin;
      bin.subtype = n.aux;
      bin.value.resize(n.count);
      if (n.count != 0)
        std::memcpy(bin.value.data(), arena.data() + n.payload, n.count);
      return encode_native_value(bin, writer);
    }
    case DomKind::Instant:
      return encode_native_value(dom_read_pod<InstantValue>(arena, n.payload),
                                 writer);
    case DomKind::LocalDate:
      return encode_native_value(dom_read_pod<LocalDateValue>(arena, n.payload),
                                 writer);
    case DomKind::LocalTime:
      return encode_native_value(dom_read_pod<LocalTimeValue>(arena, n.payload),
                                 writer);
    case DomKind::LocalDateTime:
      return encode_native_value(
          dom_read_pod<LocalDateTimeValue>(arena, n.payload), writer);
    case DomKind::OffsetDateTime:
      return encode_native_value(
          dom_read_pod<OffsetDateTimeValue>(arena, n.payload), writer);
    case DomKind::Decimal128:
      return encode_native_value(dom_read_pod<Decimal128Value>(arena, n.payload),
                                 writer);
    case DomKind::ObjectId:
      return encode_native_value(dom_read_pod<ObjectIdValue>(arena, n.payload),
                                 writer);
    case DomKind::BsonTimestamp:
      return encode_native_value(
          dom_read_pod<BsonTimestampValue>(arena, n.payload), writer);
    case DomKind::Extension: {
      ExtensionValue ext;
      ext.type = std::bit_cast<std::int8_t>(n.aux);
      ext.payload.resize(n.count);
      if (n.count != 0)
        std::memcpy(ext.payload.data(), arena.data() + n.payload, n.count);
      return encode_native_value(ext, writer);
    }
    case DomKind::Array: {
      if (!encode_token(writer, TokenType::ArrayBegin)) return false;
      std::size_t elem_index = 0;
      const auto arr = *view.as<DomArrayView>();
      for (const auto elem : arr) {
        if (!encode_at(
                writer,
                [&]() -> PathSegment {
                  return PathSegment::element(elem_index);
                },
                [&]() -> bool { return encode_dom_node(elem, writer); }))
          return false;
        ++elem_index;
      }
      return encode_token(writer, TokenType::ArrayEnd);
    }
    case DomKind::Object: {
      if (!encode_token(writer, TokenType::ObjectBegin)) return false;
      std::size_t ordinal = 0;
      const auto obj = *view.as<DomObjectView>();
      for (const auto [key, val] : obj) {
        if (!encode_mapping_member(
                writer, ordinal,
                [&]() -> PathSegment { return PathSegment::key(key, ordinal); },
                [&]() -> bool { return encode_native_value(key, writer); },
                [&]() -> bool { return encode_dom_node(val, writer); }))
          return false;
        ++ordinal;
      }
      return encode_token(writer, TokenType::ObjectEnd);
    }
  }
  return encode_error(writer, ErrorCode::invalid_state, "unknown DOM kind");
}

template <class W>
auto encode_dom_value(DomView dom, W& writer) -> bool {
  return ext::EncodeDom<std::remove_cvref_t<W>>{}(dom, writer);
}

}  // namespace hosq::detail

namespace hosq::ext {

template <class W>
auto EncodeDom<W>::operator()(DomView dom, W& writer) const -> bool {
  if (dom.empty())
    return ::hosq::detail::encode_error(writer, ErrorCode::invalid_state,
                                        "DOM has no value to encode");
  return ::hosq::detail::encode_dom_node(dom, writer);
}

}  // namespace hosq::ext
