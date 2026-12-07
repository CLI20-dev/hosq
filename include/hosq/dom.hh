#pragma once

#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "hosq/bytes_view.hh"
#include "hosq/context.hh"
#include "hosq/detail/byte_data.hh"
#include "hosq/detail/native_encode.hh"
#include "hosq/detail/native_reader.hh"
#include "hosq/error.hh"
#include "hosq/extended_value_types.hh"
#include "hosq/pipeline.hh"
#include "hosq/pipeline/scan.hh"
#include "hosq/pipeline/string.hh"
#include "hosq/reader_base.hh"
#include "hosq/scalar_codec.hh"
#include "hosq/value_types.hh"
#include "hosq/view.hh"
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

class Dom;

namespace ext {

template <ReaderConcept R>
struct DecodeDom;

}  // namespace ext

namespace detail {

struct DomInternalAccess;

template <class W>
auto encode_dom_value(const Dom& dom, W& writer) -> bool;

struct DomNode;
struct DomData;

}  // namespace detail

/// Format-independent owned DOM backed by an immutable preorder value tape.
/// Copies and child selections share ownership without duplicating storage.
class Dom {
 public:
  Dom() = default;

  [[nodiscard]] auto empty() const noexcept -> bool;

  explicit operator bool() const noexcept;

  [[nodiscard]] auto kind() const noexcept -> DomKind;

  [[nodiscard]] auto is_null() const noexcept -> bool;

  [[nodiscard]] auto is_bool() const noexcept -> bool;

  [[nodiscard]] auto is_int64() const noexcept -> bool;

  [[nodiscard]] auto is_uint64() const noexcept -> bool;

  [[nodiscard]] auto is_double() const noexcept -> bool;

  [[nodiscard]] auto is_number() const noexcept -> bool;

  [[nodiscard]] auto is_string() const noexcept -> bool;

  [[nodiscard]] auto is_binary() const noexcept -> bool;

  [[nodiscard]] auto is_array() const noexcept -> bool;

  [[nodiscard]] auto is_object() const noexcept -> bool;

  [[nodiscard]] auto as_bool() const noexcept -> std::optional<bool>;

  [[nodiscard]] auto as_int64() const noexcept -> std::optional<std::int64_t>;

  [[nodiscard]] auto as_uint64() const noexcept -> std::optional<std::uint64_t>;

  [[nodiscard]] auto as_double() const noexcept -> std::optional<double>;

  [[nodiscard]] auto as_string() const noexcept
      -> std::optional<std::string_view>;

  [[nodiscard]] auto as_binary() const -> std::optional<BytesValue>;

  template <class T>
  [[nodiscard]] auto as() const -> std::optional<T>;

  /// Element count for Array/Object, or 0 for other kinds.
  [[nodiscard]] auto size() const noexcept -> std::size_t;

  [[nodiscard]] auto at(std::size_t index) const -> std::optional<Dom>;

  [[nodiscard]] auto at(std::string_view key) const -> std::optional<Dom>;

  template <class Fn>
  void for_each_element(Fn&& fn) const;

  template <class Fn>
  void for_each_member(Fn&& fn) const;

  friend auto operator==(const Dom& a, const Dom& b) -> bool {
    if (a.empty() != b.empty()) return false;
    if (a.empty()) return true;
    return equal_subtree(*a.data_, a.root_, *b.data_, b.root_);
  }

  template <class W>
  friend auto hosq_encode_custom_value(const Dom& dom, W& writer) -> bool {
    return detail::encode_dom_value(dom, writer);
  }

 private:
  friend class DomReader;
  template <ReaderConcept R>
  friend struct ext::DecodeDom;
  friend struct detail::DomInternalAccess;

  Dom(std::shared_ptr<const detail::DomData> data, std::uint32_t root) noexcept;

  [[nodiscard]] auto node() const noexcept -> const detail::DomNode&;

  static auto equal_subtree(const detail::DomData& da, std::uint32_t ia,
                            const detail::DomData& db, std::uint32_t ib) -> bool;

  std::shared_ptr<const detail::DomData> data_;
  std::uint32_t root_ = 0;
};

/// Reader that replays a hosq::Dom value through standard HOSQ pipelines.
class DomReader : public ReaderBase<DomReader> {
  struct Frame {
    std::uint32_t end = 0;
    bool is_object = false;
  };

 public:
  using input_type = Dom;

  struct state_type {
    std::shared_ptr<const detail::DomData> data;
    std::uint32_t root = 0;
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

  void reset(state_type& s, const input_type& in) const;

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

namespace ext {

/// Default format-independent DOM capture fallback. Format backends may
/// specialize this extension point for faster direct tape construction.
template <ReaderConcept R>
struct DecodeDom {
  template <class T, TryPhase Phase>
  auto operator()(const ObjectView&, DecodeContext<T, R, Phase>& ctx,
                  std::size_t max_depth = 128) const -> Dom;

  template <class T, TryPhase Phase>
  auto operator()(const ArrayView&, DecodeContext<T, R, Phase>& ctx,
                  std::size_t max_depth = 128) const -> Dom;

  template <class T, TryPhase Phase>
  auto operator()(const ScalarView&, DecodeContext<T, R, Phase>& ctx,
                  std::size_t max_depth = 128) const -> Dom;

  template <class T, TryPhase Phase>
  auto operator()(const ScalarView&, const DecodeContext<T, R, Phase>& ctx,
                  std::size_t max_depth = 128) const -> Dom;

  template <class T, TryPhase Phase>
  auto operator()(DecodeContext<T, R, Phase>& ctx,
                  std::size_t max_depth = 128) const -> Dom;

 private:
  static auto capture(R& reader, typename R::state_type& state,
                      std::size_t max_depth) -> Dom;
};

}  // namespace ext

namespace decode {
namespace detail {

template <std::size_t MaxDepth = 128>
struct DecodeDomImpl {
  template <class View, class Context>
    requires(std::same_as<std::remove_cvref_t<View>, ScalarView> ||
             (!std::is_const_v<Context> &&
              (std::same_as<std::remove_cvref_t<View>, ObjectView> ||
               std::same_as<std::remove_cvref_t<View>, ArrayView>)))
  auto operator()(const View& view, Context& ctx) const -> Dom;

  template <class Context>
    requires(!std::is_const_v<Context>)
  auto operator()(Context& ctx) const -> Dom;
};

}  // namespace detail

/// Capture any value (or the value already checked by scan::object/array/scalar)
/// into a format-independent hosq::Dom.
inline constexpr auto dom = step<detail::DecodeDomImpl<128>>;

template <std::size_t MaxDepth>
inline constexpr auto dom_with_depth = step<detail::DecodeDomImpl<MaxDepth>>;

}  // namespace decode

namespace encode {
namespace detail {

struct EncodeDomImpl {
  template <class Context>
  auto operator()(const Dom& dom, Context& ctx) const -> void;
};

}  // namespace detail

/// Encode a hosq::Dom value to any Writer.
inline constexpr auto dom = step<detail::EncodeDomImpl>;

}  // namespace encode

}  // namespace hosq

/*******************************************************************************
 * Implementation
 ******************************************************************************/

namespace hosq::detail {

// Preorder tape node. Scalars store inline bit patterns or an arena span.
// Containers store their element/member count and the tape index immediately
// following their subtree so skipping any child is O(1).
struct DomNode {
  DomKind kind = DomKind::Null;
  std::uint8_t aux = 0;  // bool value, BytesValue::subtype, or Extension::type
  std::uint32_t next = 0;
  std::uint32_t count = 0;  // byte length or element/member count
  std::uint64_t payload = 0;
};

struct DomData {
  std::vector<DomNode> nodes;
  std::string arena;

  auto append_bytes(const void* ptr, std::size_t size) -> std::uint64_t;

  template <class T>
  auto read_pod(std::uint64_t offset) const noexcept -> T;

  [[nodiscard]] auto string_at(const DomNode& node) const noexcept
      -> std::string_view;
};

struct DomInternalAccess {
  static auto make(std::shared_ptr<const DomData> data, std::uint32_t root = 0)
      -> Dom;

  static auto data(const Dom& dom) noexcept
      -> const std::shared_ptr<const DomData>&;

  static auto root(const Dom& dom) noexcept -> std::uint32_t;
};

template <class R, class State>
void resolve_dom_scalar_token(R& reader, State& state);

template <class T, class R, class State>
auto try_read_extended(R& reader, const State& state, T& out) -> bool;

template <class R>
auto decode_dom_string_scalar(R& reader, typename R::state_type& state,
                              std::string& out) -> bool;

template <class R>
auto append_dom_scalar(DomData& data, R& reader, typename R::state_type& state)
    -> bool;

template <class R>
auto append_dom_value(DomData& data, R& reader, typename R::state_type& state,
                      std::size_t depth, std::size_t max_depth) -> bool;

template <class W>
auto encode_dom_node(const DomData& data, std::uint32_t idx, W& writer) -> bool;

template <class W>
auto encode_dom_value(const Dom& dom, W& writer) -> bool;

inline auto DomData::append_bytes(const void* ptr, std::size_t size)
    -> std::uint64_t {
  const auto offset = static_cast<std::uint64_t>(arena.size());
  if (size != 0) arena.append(static_cast<const char*>(ptr), size);
  return offset;
}

template <class T>
auto DomData::read_pod(std::uint64_t offset) const noexcept -> T {
  T value{};
  std::memcpy(&value, arena.data() + offset, sizeof(T));
  return value;
}

inline auto DomData::string_at(const DomNode& node) const noexcept
    -> std::string_view {
  // The node records the range written to the arena by append_bytes().
  return {arena.data() + node.payload, node.count};
}

}  // namespace hosq::detail

namespace hosq {

inline auto Dom::empty() const noexcept -> bool {
  return !data_ || root_ >= data_->nodes.size();
}

inline Dom::operator bool() const noexcept { return !empty(); }

inline auto Dom::kind() const noexcept -> DomKind {
  return empty() ? DomKind::Null : node().kind;
}

inline auto Dom::is_null() const noexcept -> bool {
  return !empty() && node().kind == DomKind::Null;
}

inline auto Dom::is_bool() const noexcept -> bool {
  return !empty() && node().kind == DomKind::Bool;
}

inline auto Dom::is_int64() const noexcept -> bool {
  return !empty() && node().kind == DomKind::Int64;
}

inline auto Dom::is_uint64() const noexcept -> bool {
  return !empty() && node().kind == DomKind::Uint64;
}

inline auto Dom::is_double() const noexcept -> bool {
  return !empty() && node().kind == DomKind::Double;
}

inline auto Dom::is_number() const noexcept -> bool {
  if (empty()) return false;
  const auto k = node().kind;
  return k == DomKind::Int64 || k == DomKind::Uint64 || k == DomKind::Double;
}

inline auto Dom::is_string() const noexcept -> bool {
  return !empty() && node().kind == DomKind::String;
}

inline auto Dom::is_binary() const noexcept -> bool {
  return !empty() && node().kind == DomKind::Binary;
}

inline auto Dom::is_array() const noexcept -> bool {
  return !empty() && node().kind == DomKind::Array;
}

inline auto Dom::is_object() const noexcept -> bool {
  return !empty() && node().kind == DomKind::Object;
}

inline auto Dom::as_bool() const noexcept -> std::optional<bool> {
  if (!is_bool()) return std::nullopt;
  return node().aux != 0;
}

inline auto Dom::as_int64() const noexcept -> std::optional<std::int64_t> {
  if (!is_int64()) return std::nullopt;
  return std::bit_cast<std::int64_t>(node().payload);
}

inline auto Dom::as_uint64() const noexcept -> std::optional<std::uint64_t> {
  if (is_uint64()) return node().payload;
  if (is_int64()) {
    const auto v = std::bit_cast<std::int64_t>(node().payload);
    if (v >= 0) return static_cast<std::uint64_t>(v);
  }
  return std::nullopt;
}

inline auto Dom::as_double() const noexcept -> std::optional<double> {
  if (!is_double()) return std::nullopt;
  return std::bit_cast<double>(node().payload);
}

inline auto Dom::as_string() const noexcept -> std::optional<std::string_view> {
  if (!is_string()) return std::nullopt;
  return data_->string_at(node());
}

inline auto Dom::as_binary() const -> std::optional<BytesValue> {
  if (!is_binary()) return std::nullopt;
  const auto& n = node();
  BytesValue out;
  out.subtype = n.aux;
  out.value.resize(n.count);
  if (n.count != 0)
    std::memcpy(out.value.data(), data_->arena.data() + n.payload, n.count);
  return out;
}

template <class T>
auto Dom::as() const -> std::optional<T> {
  if (empty()) return std::nullopt;
  const auto& n = node();
  if constexpr (std::same_as<T, bool>) {
    return as_bool();
  } else if constexpr (std::same_as<T, std::int64_t>) {
    return as_int64();
  } else if constexpr (std::same_as<T, std::uint64_t>) {
    return as_uint64();
  } else if constexpr (std::same_as<T, double>) {
    return as_double();
  } else if constexpr (std::same_as<T, std::string_view>) {
    return as_string();
  } else if constexpr (std::same_as<T, std::string>) {
    if (!is_string()) return std::nullopt;
    return std::string(data_->string_at(n));
  } else if constexpr (std::same_as<T, BytesValue>) {
    return as_binary();
  } else if constexpr (std::same_as<T, InstantValue>) {
    if (n.kind != DomKind::Instant) return std::nullopt;
    return data_->read_pod<InstantValue>(n.payload);
  } else if constexpr (std::same_as<T, LocalDateValue>) {
    if (n.kind != DomKind::LocalDate) return std::nullopt;
    return data_->read_pod<LocalDateValue>(n.payload);
  } else if constexpr (std::same_as<T, LocalTimeValue>) {
    if (n.kind != DomKind::LocalTime) return std::nullopt;
    return data_->read_pod<LocalTimeValue>(n.payload);
  } else if constexpr (std::same_as<T, LocalDateTimeValue>) {
    if (n.kind != DomKind::LocalDateTime) return std::nullopt;
    return data_->read_pod<LocalDateTimeValue>(n.payload);
  } else if constexpr (std::same_as<T, OffsetDateTimeValue>) {
    if (n.kind != DomKind::OffsetDateTime) return std::nullopt;
    return data_->read_pod<OffsetDateTimeValue>(n.payload);
  } else if constexpr (std::same_as<T, Decimal128Value>) {
    if (n.kind != DomKind::Decimal128) return std::nullopt;
    return data_->read_pod<Decimal128Value>(n.payload);
  } else if constexpr (std::same_as<T, ObjectIdValue>) {
    if (n.kind != DomKind::ObjectId) return std::nullopt;
    return data_->read_pod<ObjectIdValue>(n.payload);
  } else if constexpr (std::same_as<T, BsonTimestampValue>) {
    if (n.kind != DomKind::BsonTimestamp) return std::nullopt;
    return data_->read_pod<BsonTimestampValue>(n.payload);
  } else if constexpr (std::same_as<T, ExtensionValue>) {
    if (n.kind != DomKind::Extension) return std::nullopt;
    ExtensionValue out;
    out.type = std::bit_cast<std::int8_t>(n.aux);
    out.payload.resize(n.count);
    if (n.count != 0)
      std::memcpy(out.payload.data(), data_->arena.data() + n.payload, n.count);
    return out;
  } else {
    return std::nullopt;
  }
}

inline auto Dom::size() const noexcept -> std::size_t {
  if (empty()) return 0;
  const auto k = node().kind;
  if (k == DomKind::Array || k == DomKind::Object) return node().count;
  return 0;
}

inline auto Dom::at(std::size_t index) const -> std::optional<Dom> {
  if (!is_array() || index >= node().count) return std::nullopt;
  std::uint32_t cur = root_ + 1;
  for (std::size_t i = 0; i < index; ++i) cur = data_->nodes[cur].next;
  return Dom(data_, cur);
}

inline auto Dom::at(std::string_view key) const -> std::optional<Dom> {
  if (!is_object()) return std::nullopt;
  const std::uint32_t end = node().next;
  std::uint32_t cur = root_ + 1;
  while (cur < end) {
    const auto& key_node = data_->nodes[cur];
    const std::uint32_t val_idx = key_node.next;
    if (data_->string_at(key_node) == key) return Dom(data_, val_idx);
    cur = data_->nodes[val_idx].next;
  }
  return std::nullopt;
}

template <class Fn>
// Each invocation uses the same callback as an lvalue.
// NOLINTNEXTLINE(cppcoreguidelines-missing-std-forward)
void Dom::for_each_element(Fn&& fn) const {
  if (!is_array()) return;
  const std::uint32_t end = node().next;
  std::uint32_t cur = root_ + 1;
  while (cur < end) {
    fn(Dom(data_, cur));
    cur = data_->nodes[cur].next;
  }
}

template <class Fn>
// Each invocation uses the same callback as an lvalue.
// NOLINTNEXTLINE(cppcoreguidelines-missing-std-forward)
void Dom::for_each_member(Fn&& fn) const {
  if (!is_object()) return;
  const std::uint32_t end = node().next;
  std::uint32_t cur = root_ + 1;
  while (cur < end) {
    const auto& key_node = data_->nodes[cur];
    const std::uint32_t val_idx = key_node.next;
    fn(data_->string_at(key_node), Dom(data_, val_idx));
    cur = data_->nodes[val_idx].next;
  }
}

inline Dom::Dom(std::shared_ptr<const detail::DomData> data,
                std::uint32_t root) noexcept
    : data_(std::move(data)), root_(root) {}

inline auto Dom::node() const noexcept -> const detail::DomNode& {
  return data_->nodes[root_];
}

inline auto Dom::equal_subtree(const detail::DomData& da, std::uint32_t ia,
                               const detail::DomData& db, std::uint32_t ib)
    -> bool {
  const auto& na = da.nodes[ia];
  const auto& nb = db.nodes[ib];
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
      return da.string_at(na) == db.string_at(nb);
    case DomKind::Binary:
    case DomKind::Extension:
      return na.aux == nb.aux && da.string_at(na) == db.string_at(nb);
    case DomKind::Instant:
      return da.read_pod<InstantValue>(na.payload) ==
             db.read_pod<InstantValue>(nb.payload);
    case DomKind::LocalDate:
      return da.read_pod<LocalDateValue>(na.payload) ==
             db.read_pod<LocalDateValue>(nb.payload);
    case DomKind::LocalTime:
      return da.read_pod<LocalTimeValue>(na.payload) ==
             db.read_pod<LocalTimeValue>(nb.payload);
    case DomKind::LocalDateTime:
      return da.read_pod<LocalDateTimeValue>(na.payload) ==
             db.read_pod<LocalDateTimeValue>(nb.payload);
    case DomKind::OffsetDateTime:
      return da.read_pod<OffsetDateTimeValue>(na.payload) ==
             db.read_pod<OffsetDateTimeValue>(nb.payload);
    case DomKind::Decimal128:
      return da.read_pod<Decimal128Value>(na.payload) ==
             db.read_pod<Decimal128Value>(nb.payload);
    case DomKind::ObjectId:
      return da.read_pod<ObjectIdValue>(na.payload) ==
             db.read_pod<ObjectIdValue>(nb.payload);
    case DomKind::BsonTimestamp:
      return da.read_pod<BsonTimestampValue>(na.payload) ==
             db.read_pod<BsonTimestampValue>(nb.payload);
    case DomKind::Array: {
      if (na.count != nb.count) return false;
      std::uint32_t ca = ia + 1;
      std::uint32_t cb = ib + 1;
      while (ca < na.next && cb < nb.next) {
        if (!equal_subtree(da, ca, db, cb)) return false;
        ca = da.nodes[ca].next;
        cb = db.nodes[cb].next;
      }
      return ca == na.next && cb == nb.next;
    }
    case DomKind::Object: {
      if (na.count != nb.count) return false;
      // Fast path: identical member order.
      std::uint32_t ca = ia + 1;
      std::uint32_t cb = ib + 1;
      bool same_order = true;
      while (ca < na.next && cb < nb.next) {
        const auto& ka = da.nodes[ca];
        const auto& kb = db.nodes[cb];
        if (da.string_at(ka) != db.string_at(kb)) {
          same_order = false;
          break;
        }
        const std::uint32_t va = ka.next;
        const std::uint32_t vb = kb.next;
        if (!equal_subtree(da, va, db, vb)) return false;
        ca = da.nodes[va].next;
        cb = db.nodes[vb].next;
      }
      if (same_order) return ca == na.next && cb == nb.next;
      // Fallback: order-independent member matching.
      std::vector<bool> matched(nb.count, false);
      for (std::uint32_t pa = ia + 1; pa < na.next;) {
        const auto& ka = da.nodes[pa];
        const auto key_a = da.string_at(ka);
        const std::uint32_t va = ka.next;
        bool found = false;
        std::size_t idx_b = 0;
        for (std::uint32_t pb = ib + 1; pb < nb.next; ++idx_b) {
          const auto& kb = db.nodes[pb];
          const std::uint32_t vb = kb.next;
          if (!matched[idx_b] && db.string_at(kb) == key_a &&
              equal_subtree(da, va, db, vb)) {
            matched[idx_b] = true;
            found = true;
            break;
          }
          pb = db.nodes[vb].next;
        }
        if (!found) return false;
        pa = da.nodes[va].next;
      }
      return true;
    }
  }
  return false;
}

}  // namespace hosq

namespace hosq::detail {

inline auto DomInternalAccess::make(std::shared_ptr<const DomData> data,
                                    std::uint32_t root) -> Dom {
  return {std::move(data), root};
}

inline auto DomInternalAccess::data(const Dom& dom) noexcept
    -> const std::shared_ptr<const DomData>& {
  return dom.data_;
}

inline auto DomInternalAccess::root(const Dom& dom) noexcept -> std::uint32_t {
  return dom.root_;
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

inline void DomReader::reset(state_type& s, const input_type& in) const {
  s = {};
  if (in.empty()) return;
  s.data = in.data_;
  s.root = in.root_;
  s.next_idx = in.root_;
}

inline auto DomReader::next_token_impl(state_type& s) const -> bool {
  if (s.failure) return false;
  if (!s.data || s.root >= s.data->nodes.size()) {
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
    return emit_node(s, s.root);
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
  if (!s.data) return BytesView{nullptr, 0};
  return BytesView::from_string_view(s.data->arena);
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
  out = s.data->string_at(*n);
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
    std::memcpy(out.value.data(), s.data->arena.data() + n->payload, n->count);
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
    std::memcpy(out.payload.data(), s.data->arena.data() + n->payload, n->count);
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
  out = s.data->read_pod<T>(n->payload);
  return true;
}

inline auto DomReader::current_node(const state_type& s) noexcept
    -> const detail::DomNode* {
  if (s.failure || !s.data || s.current_idx >= s.data->nodes.size())
    return nullptr;
  return &s.data->nodes[s.current_idx];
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
  const auto& n = s.data->nodes[idx];
  s.current_idx = idx;
  if (n.kind == DomKind::Object) {
    s.frames.push_back({.end = n.next, .is_object = true});
    s.next_idx = idx + 1;
    s.token = {.offset = idx,
               .length = 0,
               .type = TokenType::ObjectBegin,
               .context = 0};
    return true;
  }
  if (n.kind == DomKind::Array) {
    s.frames.push_back({.end = n.next, .is_object = false});
    s.next_idx = idx + 1;
    s.token = {
        .offset = idx, .length = 0, .type = TokenType::ArrayBegin, .context = 0};
    return true;
  }
  s.next_idx = n.next;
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

template <class R, class State>
void resolve_dom_scalar_token(R& reader, State& state) {
  DecodeContext<void, R> ctx{reader, state};
  if constexpr (requires { ext::ScanScalar<R>::resolved(ctx); })
    (void)ext::ScanScalar<R>::resolved(ctx);
  else
    (void)ext::ScanScalar<R>{}(ctx);
}

template <class T, class R, class State>
auto try_read_extended(R& reader, const State& state, T& out) -> bool {
  if constexpr (requires { reader.read_semantic(state, out); }) {
    if (reader.read_semantic(state, out)) return true;
    if constexpr (requires { reader.clear_error(state); })
      reader.clear_error(state);
  }
  return false;
}

template <class R>
auto decode_dom_string_scalar(R& reader, typename R::state_type& state,
                              std::string& out) -> bool {
  out.clear();
  resolve_dom_scalar_token(reader, state);
  if (reader_error(reader, state)) return false;
  if constexpr (requires { reader.read_string(state, out); }) {
    return reader.read_string(state, out);
  } else {
    DecodeContext<void, R> ctx{reader, state};
    const auto view = ext::ScanScalar<R>{}(ctx);
    if (reader_error(reader, state)) return false;
    std::string_view raw;
    if (!ext::DecodeStringSource<R>{}(view, ctx, raw)) return false;
    out.assign(raw);
    if constexpr (reader_traits_t<R>::format != Format::unknown) {
      out = ext::UnescapeString<R, reader_traits_t<R>::format>{}(std::move(out),
                                                                 ctx);
      if (reader_error(reader, state)) return false;
    }
    return true;
  }
}

template <class R>
auto append_dom_scalar(DomData& data, R& reader, typename R::state_type& state)
    -> bool {
  resolve_dom_scalar_token(reader, state);
  if (reader_error(reader, state)) return false;
  const auto& tok = reader.current_token(state);
  const auto next = static_cast<std::uint32_t>(data.nodes.size() + 1);

  auto push_pod = [&]<class T>(DomKind kind, const T& val) -> bool {
    const auto off = data.append_bytes(&val, sizeof(T));
    data.nodes.push_back({.kind = kind,
                          .next = next,
                          .count = static_cast<std::uint32_t>(sizeof(T)),
                          .payload = off});
    return true;
  };

  auto push_number = [&](const SemanticNumber& num) -> bool {
    if (const auto* i = std::get_if<std::int64_t>(&num.value)) {
      data.nodes.push_back({.kind = DomKind::Int64,
                            .next = next,
                            .payload = std::bit_cast<std::uint64_t>(*i)});
    } else if (const auto* u = std::get_if<std::uint64_t>(&num.value)) {
      if (*u <=
          static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
        data.nodes.push_back({.kind = DomKind::Int64,
                              .next = next,
                              .payload = std::bit_cast<std::uint64_t>(
                                  static_cast<std::int64_t>(*u))});
      } else {
        data.nodes.push_back(
            {.kind = DomKind::Uint64, .next = next, .payload = *u});
      }
    } else {
      const double d = std::get<double>(num.value);
      data.nodes.push_back({.kind = DomKind::Double,
                            .next = next,
                            .payload = std::bit_cast<std::uint64_t>(d)});
    }
    return true;
  };

  // JSON readers classify scalars via JsonTokenContext (string vs literal).
  if constexpr (reader_traits_t<R>::format == Format::json) {
    DecodeContext<void, R> ctx{reader, state};
    const auto view = ext::ScanScalar<R>{}(ctx);
    if (reader_error(reader, state)) return false;
    if (tok.context == static_cast<std::uint8_t>(JsonTokenContext::string)) {
      std::string text;
      if (!decode_dom_string_scalar(reader, state, text)) return false;
      const auto off = data.append_bytes(text.data(), text.size());
      data.nodes.push_back({.kind = DomKind::String,
                            .next = next,
                            .count = static_cast<std::uint32_t>(text.size()),
                            .payload = off});
      return true;
    }
    const auto raw =
        reader.input(state).as_string_view().substr(tok.offset, tok.length);
    if (raw.empty()) {
      report_reader_error(reader, state,
                          {.code = ErrorCode::invalid_token,
                           .offset = tok.offset,
                           .detail = "empty JSON literal"});
      return false;
    }
    if (raw.front() == 'n') {
      std::nullptr_t nil{};
      if (!ext::DecodeSemanticScalar<R>{}(view, ctx, nil)) return false;
      data.nodes.push_back({.kind = DomKind::Null, .next = next});
      return true;
    }
    if (raw.front() == 't' || raw.front() == 'f') {
      bool b = false;
      if (!ext::DecodeSemanticScalar<R>{}(view, ctx, b)) return false;
      data.nodes.push_back({.kind = DomKind::Bool,
                            .aux = static_cast<std::uint8_t>(b ? 1 : 0),
                            .next = next});
      return true;
    }
    const bool has_float_syntax =
        raw.find_first_of(".eE") != std::string_view::npos;
    SemanticNumber num{};
    num.requested = has_float_syntax ? SemanticNumber::Category::floating
                                     : SemanticNumber::Category::integer;
    if (ext::DecodeSemanticScalar<R>{}(view, ctx, num)) return push_number(num);
    // Large integer literals outside int64/uint64 range fall back to double.
    if (!has_float_syntax &&
        reader_error(reader, state).code == ErrorCode::out_of_range) {
      if constexpr (requires { reader.clear_error(state); }) {
        reader.clear_error(state);
        num = {};
        num.requested = SemanticNumber::Category::floating;
        if (ext::DecodeSemanticScalar<R>{}(view, ctx, num))
          return push_number(num);
      }
    }
    return false;
  } else {
    using C = NativeContext;
    const auto ctx_kind = static_cast<C>(tok.context);
    switch (ctx_kind) {
      case C::null: {
        std::nullptr_t nil{};
        if constexpr (requires { reader.read_semantic(state, nil); }) {
          if (!reader.read_semantic(state, nil)) return false;
        }
        data.nodes.push_back({.kind = DomKind::Null, .next = next});
        return true;
      }
      case C::boolean: {
        bool b = false;
        if constexpr (requires { reader.read_semantic(state, b); }) {
          if (!reader.read_semantic(state, b)) return false;
        } else {
          report_reader_error(reader, state,
                              {.code = ErrorCode::unsupported_type,
                               .offset = tok.offset,
                               .detail = "reader cannot decode boolean"});
          return false;
        }
        data.nodes.push_back({.kind = DomKind::Bool,
                              .aux = static_cast<std::uint8_t>(b ? 1 : 0),
                              .next = next});
        return true;
      }
      case C::number: {
        SemanticNumber num{};
        if constexpr (requires { reader.read_semantic(state, num); }) {
          if (!reader.read_semantic(state, num)) return false;
          return push_number(num);
        }
        report_reader_error(reader, state,
                            {.code = ErrorCode::unsupported_type,
                             .offset = tok.offset,
                             .detail = "reader cannot decode number"});
        return false;
      }
      case C::string: {
        std::string text;
        if (!decode_dom_string_scalar(reader, state, text)) return false;
        const auto off = data.append_bytes(text.data(), text.size());
        data.nodes.push_back({.kind = DomKind::String,
                              .next = next,
                              .count = static_cast<std::uint32_t>(text.size()),
                              .payload = off});
        return true;
      }
      case C::binary: {
        BytesValue bin;
        if constexpr (requires { reader.read_bytes(state, bin); }) {
          if (!reader.read_bytes(state, bin)) return false;
          const auto off = data.append_bytes(bin.value.data(), bin.value.size());
          data.nodes.push_back(
              {.kind = DomKind::Binary,
               .aux = bin.subtype,
               .next = next,
               .count = static_cast<std::uint32_t>(bin.value.size()),
               .payload = off});
          return true;
        }
        report_reader_error(reader, state,
                            {.code = ErrorCode::unsupported_type,
                             .offset = tok.offset,
                             .detail = "reader cannot decode binary"});
        return false;
      }
      case C::datetime: {
        OffsetDateTimeValue odt{};
        if (try_read_extended(reader, state, odt))
          return push_pod(DomKind::OffsetDateTime, odt);
        LocalDateTimeValue ldt{};
        if (try_read_extended(reader, state, ldt))
          return push_pod(DomKind::LocalDateTime, ldt);
        LocalDateValue ld{};
        if (try_read_extended(reader, state, ld))
          return push_pod(DomKind::LocalDate, ld);
        LocalTimeValue lt{};
        if (try_read_extended(reader, state, lt))
          return push_pod(DomKind::LocalTime, lt);
        InstantValue inst{};
        if (try_read_extended(reader, state, inst))
          return push_pod(DomKind::Instant, inst);
        report_reader_error(reader, state,
                            {.code = ErrorCode::unsupported_type,
                             .offset = tok.offset,
                             .detail = "reader cannot decode datetime"});
        return false;
      }
      case C::extension: {
        InstantValue inst{};
        if (try_read_extended(reader, state, inst))
          return push_pod(DomKind::Instant, inst);
        Decimal128Value dec{};
        if (try_read_extended(reader, state, dec))
          return push_pod(DomKind::Decimal128, dec);
        ObjectIdValue oid{};
        if (try_read_extended(reader, state, oid))
          return push_pod(DomKind::ObjectId, oid);
        BsonTimestampValue ts{};
        if (try_read_extended(reader, state, ts))
          return push_pod(DomKind::BsonTimestamp, ts);
        ExtensionValue ext{};
        if (try_read_extended(reader, state, ext)) {
          const auto off =
              data.append_bytes(ext.payload.data(), ext.payload.size());
          data.nodes.push_back(
              {.kind = DomKind::Extension,
               .aux = std::bit_cast<std::uint8_t>(ext.type),
               .next = next,
               .count = static_cast<std::uint32_t>(ext.payload.size()),
               .payload = off});
          return true;
        }
        report_reader_error(reader, state,
                            {.code = ErrorCode::unsupported_type,
                             .offset = tok.offset,
                             .detail = "reader cannot decode extension"});
        return false;
      }
      case C::none: {
        std::string text;
        if (decode_dom_string_scalar(reader, state, text)) {
          const auto off = data.append_bytes(text.data(), text.size());
          data.nodes.push_back({.kind = DomKind::String,
                                .next = next,
                                .count = static_cast<std::uint32_t>(text.size()),
                                .payload = off});
          return true;
        }
        return false;
      }
    }
    return false;
  }
}

template <class R>
auto append_dom_value(DomData& data, R& reader, typename R::state_type& state,
                      std::size_t depth, std::size_t max_depth) -> bool {
  if (reader_error(reader, state)) return false;
  const auto tok = reader.current_token(state);
  if (tok.type == TokenType::Scalar)
    return append_dom_scalar(data, reader, state);

  if (tok.type != TokenType::ObjectBegin && tok.type != TokenType::ArrayBegin) {
    report_reader_error(
        reader, state,
        {.code = ErrorCode::type_mismatch,
         .offset = tok.offset,
         .detail = "decode::dom expected scalar, array, or object"});
    return false;
  }
  if (depth >= max_depth) {
    report_reader_error(reader, state,
                        {.code = ErrorCode::depth_limit_exceeded,
                         .offset = tok.offset,
                         .detail = "DOM max depth exceeded"});
    return false;
  }

  const bool is_object = tok.type == TokenType::ObjectBegin;
  const auto container_idx = static_cast<std::uint32_t>(data.nodes.size());
  data.nodes.push_back({.kind = is_object ? DomKind::Object : DomKind::Array});
  std::uint32_t count = 0;

  if (is_object) {
    while (true) {
      if (!reader.next_token(state)) return false;
      const auto key_tok = reader.current_token(state);
      if (key_tok.type == TokenType::ObjectEnd) break;
      if (key_tok.type != TokenType::Scalar) {
        report_reader_error(reader, state,
                            {.code = ErrorCode::type_mismatch,
                             .offset = key_tok.offset,
                             .detail = "expected object member key"});
        return false;
      }
      std::string key;
      if (!decode_dom_string_scalar(reader, state, key)) return false;
      const auto key_off = data.append_bytes(key.data(), key.size());
      const auto key_next = static_cast<std::uint32_t>(data.nodes.size() + 1);
      data.nodes.push_back({.kind = DomKind::String,
                            .next = key_next,
                            .count = static_cast<std::uint32_t>(key.size()),
                            .payload = key_off});
      if (!reader.next_token(state)) return false;
      if (!append_dom_value(data, reader, state, depth + 1, max_depth))
        return false;
      ++count;
    }
  } else {
    while (true) {
      if (!reader.next_token(state)) return false;
      if (reader.current_token(state).type == TokenType::ArrayEnd) break;
      if (!append_dom_value(data, reader, state, depth + 1, max_depth))
        return false;
      ++count;
    }
  }

  data.nodes[container_idx].count = count;
  data.nodes[container_idx].next = static_cast<std::uint32_t>(data.nodes.size());
  return true;
}

template <class W>
auto encode_dom_node(const DomData& data, std::uint32_t idx, W& writer) -> bool {
  if (writer_error(writer)) return false;
  const auto& n = data.nodes[idx];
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
      return encode_native_value(data.string_at(n), writer);
    case DomKind::Binary: {
      BytesValue bin;
      bin.subtype = n.aux;
      bin.value.resize(n.count);
      if (n.count != 0)
        std::memcpy(bin.value.data(), data.arena.data() + n.payload, n.count);
      return encode_native_value(bin, writer);
    }
    case DomKind::Instant:
      return encode_native_value(data.read_pod<InstantValue>(n.payload), writer);
    case DomKind::LocalDate:
      return encode_native_value(data.read_pod<LocalDateValue>(n.payload),
                                 writer);
    case DomKind::LocalTime:
      return encode_native_value(data.read_pod<LocalTimeValue>(n.payload),
                                 writer);
    case DomKind::LocalDateTime:
      return encode_native_value(data.read_pod<LocalDateTimeValue>(n.payload),
                                 writer);
    case DomKind::OffsetDateTime:
      return encode_native_value(data.read_pod<OffsetDateTimeValue>(n.payload),
                                 writer);
    case DomKind::Decimal128:
      return encode_native_value(data.read_pod<Decimal128Value>(n.payload),
                                 writer);
    case DomKind::ObjectId:
      return encode_native_value(data.read_pod<ObjectIdValue>(n.payload),
                                 writer);
    case DomKind::BsonTimestamp:
      return encode_native_value(data.read_pod<BsonTimestampValue>(n.payload),
                                 writer);
    case DomKind::Extension: {
      ExtensionValue ext;
      ext.type = std::bit_cast<std::int8_t>(n.aux);
      ext.payload.resize(n.count);
      if (n.count != 0)
        std::memcpy(ext.payload.data(), data.arena.data() + n.payload, n.count);
      return encode_native_value(ext, writer);
    }
    case DomKind::Array: {
      if (!encode_token(writer, TokenType::ArrayBegin)) return false;
      std::uint32_t cur = idx + 1;
      std::size_t elem_index = 0;
      while (cur < n.next) {
        if (!encode_at(
                writer,
                [&]() -> PathSegment {
                  return PathSegment::element(elem_index);
                },
                [&]() -> bool { return encode_dom_node(data, cur, writer); }))
          return false;
        cur = data.nodes[cur].next;
        ++elem_index;
      }
      return encode_token(writer, TokenType::ArrayEnd);
    }
    case DomKind::Object: {
      if (!encode_token(writer, TokenType::ObjectBegin)) return false;
      std::uint32_t cur = idx + 1;
      std::size_t ordinal = 0;
      while (cur < n.next) {
        const auto& key_node = data.nodes[cur];
        const auto key = data.string_at(key_node);
        const std::uint32_t val_idx = key_node.next;
        if (!encode_mapping_member(
                writer, ordinal,
                [&]() -> PathSegment { return PathSegment::key(key, ordinal); },
                [&]() -> bool { return encode_native_value(key, writer); },
                [&]() -> bool {
                  return encode_dom_node(data, val_idx, writer);
                }))
          return false;
        cur = data.nodes[val_idx].next;
        ++ordinal;
      }
      return encode_token(writer, TokenType::ObjectEnd);
    }
  }
  return encode_error(writer, ErrorCode::invalid_state, "unknown DOM kind");
}

template <class W>
auto encode_dom_value(const Dom& dom, W& writer) -> bool {
  if (dom.empty())
    return encode_error(writer, ErrorCode::invalid_state,
                        "DOM has no value to encode");
  return encode_dom_node(*DomInternalAccess::data(dom),
                         DomInternalAccess::root(dom), writer);
}

}  // namespace hosq::detail

namespace hosq::ext {

template <ReaderConcept R>
template <class T, TryPhase Phase>
auto DecodeDom<R>::operator()(const ObjectView&, DecodeContext<T, R, Phase>& ctx,
                              std::size_t max_depth) const -> Dom {
  return capture(ctx.reader(), ctx.reader_state(), max_depth);
}

template <ReaderConcept R>
template <class T, TryPhase Phase>
auto DecodeDom<R>::operator()(const ArrayView&, DecodeContext<T, R, Phase>& ctx,
                              std::size_t max_depth) const -> Dom {
  return capture(ctx.reader(), ctx.reader_state(), max_depth);
}

template <ReaderConcept R>
template <class T, TryPhase Phase>
auto DecodeDom<R>::operator()(const ScalarView&, DecodeContext<T, R, Phase>& ctx,
                              std::size_t max_depth) const -> Dom {
  return capture(ctx.reader(), ctx.reader_state(), max_depth);
}

template <ReaderConcept R>
template <class T, TryPhase Phase>
auto DecodeDom<R>::operator()(const ScalarView&,
                              const DecodeContext<T, R, Phase>& ctx,
                              std::size_t max_depth) const -> Dom {
  auto& reader = const_cast<R&>(ctx.reader());
  auto& state = const_cast<typename R::state_type&>(ctx.reader_state());
  return capture(reader, state, max_depth);
}

template <ReaderConcept R>
template <class T, TryPhase Phase>
auto DecodeDom<R>::operator()(DecodeContext<T, R, Phase>& ctx,
                              std::size_t max_depth) const -> Dom {
  return capture(ctx.reader(), ctx.reader_state(), max_depth);
}

template <ReaderConcept R>
inline auto DecodeDom<R>::capture(R& reader, typename R::state_type& state,
                                  std::size_t max_depth) -> Dom {
  if (::hosq::detail::reader_error(reader, state)) return {};
  auto data = std::make_shared<::hosq::detail::DomData>();
  if (!::hosq::detail::append_dom_value(*data, reader, state, 0, max_depth))
    return {};
  return ::hosq::detail::DomInternalAccess::make(std::move(data), 0);
}

}  // namespace hosq::ext

namespace hosq::decode::detail {

template <std::size_t MaxDepth>
template <class View, class Context>
  requires(std::same_as<std::remove_cvref_t<View>, ScalarView> ||
           (!std::is_const_v<Context> &&
            (std::same_as<std::remove_cvref_t<View>, ObjectView> ||
             std::same_as<std::remove_cvref_t<View>, ArrayView>)))
auto DecodeDomImpl<MaxDepth>::operator()(const View& view, Context& ctx) const
    -> Dom {
  using R = typename std::remove_cvref_t<Context>::reader_type;
  return ext::DecodeDom<R>{}(view, ctx, MaxDepth);
}

template <std::size_t MaxDepth>
template <class Context>
  requires(!std::is_const_v<Context>)
auto DecodeDomImpl<MaxDepth>::operator()(Context& ctx) const -> Dom {
  using R = typename std::remove_cvref_t<Context>::reader_type;
  return ext::DecodeDom<R>{}(ctx, MaxDepth);
}

}  // namespace hosq::decode::detail

namespace hosq::encode::detail {

template <class Context>
auto EncodeDomImpl::operator()(const Dom& dom, Context& ctx) const -> void {
  (void)::hosq::detail::encode_dom_value(dom, ctx.writer());
}

}  // namespace hosq::encode::detail
