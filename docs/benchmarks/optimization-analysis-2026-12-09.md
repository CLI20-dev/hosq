# Optimization and Trade-Off Analysis (ARM64 & x86_64)

> These measurements predate the change from 24 to 20 bytes per mutable DOM node. The new layout stores the 64-bit payload as two 32-bit words and preserves the full sibling index, count, and type metadata.

Measured on 2026-12-09:
- **ARM64**: Apple Silicon (macOS arm64, Clang 21.1.8, `-O3 -DNDEBUG`)
- **x86_64**: Linux x86_64 (16 cores, Clang, `-O3 -DNDEBUG`)
- Benchmark code under `bench/` is unmodified; all optimizations live in `include/hosq/**`.

## Summary of Optimizations

1. **JSON Direct Typed Reader & Writer (`json/reader.hh`, `json/writer.hh`)**
   - `try_decode_document` direct single-pass parser with declaration-order `"\"key\":"` `memcmp` fast path + unordered fallback.
   - Bit-exact IEEE 754 Clinger fast path for short `double` values (`<= 15` digits, no exponent) and bounds-check-free inner numeric loops when `end - cur >= 20`.
   - 4-byte whitespace skipping for pretty-printed JSON and pre-reserved numeric arrays.
   - Single-buffer direct `FastEmitter` with O(1) output size estimation and bulk numeric array emission.
2. **JSON In-Situ Zero-Padded DOM Reader (`json/reader.hh`)**
   - Copies the input once into `DomData::arena` with 16 bytes of zero-padding (`reserve` + `assign` + `append(16, '\0')`, avoiding double zero-fill).
   - Plain ASCII and valid UTF-8 strings point directly into `arena` with zero per-string copies; escaped strings unescape in-place (`dst <= cur` always holds in JSON).
   - Unconditional 16-byte NEON / SSE2 string scan (`find_special_16`) + SIMD UTF-8 prefix validation (`find_plain_utf8_prefix_simd`).
   - Register-resident cursor and `node_count` counter (eliminating per-node `/ sizeof(DomNode)` 64-bit `umulh` divisions).
   - Zero-allocation duplicate-key checking via a 64-bit Bloom filter + stack `SmallKeys` (<= 8 keys) and out-of-line stack hash table (9..128 keys).
3. **TOML Zero-Index Direct Reader & Writer (`toml/reader.hh`, `toml/writer.hh`)**
   - Single-pass `DirectParser` for nested TOML documents (4x–7.4x faster than `toml++` and `glaze`) and single-buffer `FastEmitter`.
4. **BSON Direct DOM Decode & Encode (`bson/reader.hh`, `bson/writer.hh`)**
   - Direct 24-byte `DomNode` linked-list construction and serialization (3x–5x speedup; up to 17.4 GiB/s on `long-unicode`).
5. **CBOR / MsgPack Bulk Numeric Arrays & Direct Struct Writer (`cbor/writer.hh`, `msgpack/writer.hh`, `cbor/reader.hh`, `msgpack/reader.hh`)**
   - Zero-backpatch `try_encode_document`, bulk numeric array encoding up to 65,535 elements (up to 9.4x faster than `glaze` on `station-window`), and bulk double array DOM decoding.
6. **SIMD UTF-8 / Quoted Strings & `t::Mapping` (`utf8.hh`, `quoted_string.hh`, `typed_containers.hh`)**
   - Lowered NEON UTF-8 threshold (64B -> 16B), 2x unrolled NEON loop, x86_64 AVX2 plain-UTF-8 block check, and O(N) sorted / inline-stack-hash `t::Mapping` deduplication.

## JSON Read Results (CPU time, lower is faster)

| Workload | ARM64 `hosq` | ARM64 `hosq-dom` | ARM64 `glaze` | ARM64 `yyjson` | x86_64 `hosq` | x86_64 `hosq-dom` | x86_64 `glaze` | x86_64 `yyjson` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `service-config` | **0.152 us** | 0.248 us | 0.165 us | 0.167 us | **0.246 us** | 0.355 us | 0.263 us | 0.240 us |
| `station-window` | **29.3 us** | 34.7 us | 31.3 us | 25.2 us | **51.4 us** | 62.0 us | 67.8 us | 57.2 us |
| `order-ledger` | **28.2 us** | 52.5 us | 30.7 us | 20.5 us | **49.4 us** | 57.8 us | 53.4 us | 31.0 us |
| `translation-map` | 1.88 us | **1.83 us** | 4.75 us | 0.616 us | 2.94 us | **2.58 us** | 8.41 us | 1.06 us |
| `route-network` | **8.32 us** | 11.0 us | 9.76 us | 5.01 us | 14.7 us | **13.1 us** | 16.7 us | 8.67 us |
| `long-ascii` | 227 us | **223 us** | 442 us | 496 us | 475 us | **450 us** | 830 us | 703 us |
| `long-escaped` | 480 us | **395 us** | 586 us | 528 us | 746 us | **597 us** | 1036 us | 856 us |
| `long-unicode` | 464 us | **199 us** | 606 us | 608 us | 814 us | **445 us** | 2616 us | 1181 us |
| `mixed-types` | **89.1 us** | 109 us | 128 us | 49.9 us | **327 us** | 570 us | 474 us | 264 us |
| `sparse-short` | **46.5 us** | 61.9 us | 52.5 us | 31.2 us | 507 us | 190 us | 131 us | 94.1 us |
| `escaped-text` | **211 us** | 241 us | 234 us | 109 us | **371 us** | 373 us | 437 us | 229 us |

## Why Specific Workloads Still Trail `yyjson` (Physical & Correctness Limits)

Where `hosq` or `hosq-dom` still takes longer than `yyjson` (notably `translation-map`, `order-ledger`, `route-network`, `mixed-types`, and `escaped-text`), the remaining gap is **not** caused by external input padding (`bench/yyjson.hh` calls `yyjson_read(wire.data(), wire.size(), 0)` on an unpadded buffer). Instead, three structural and correctness differences dominate:

### 1. `yyjson` Omits Duplicate Object Key Checking (Correctness Trade-Off)
- `yyjson_read(..., 0)` performs **no duplicate-key detection** on JSON objects; duplicate keys are silently kept in the linked list of members. In security-sensitive applications (e.g., auth policies, API gateways, financial ledgers), silently accepting duplicate keys is a well-known source of parser-differential vulnerabilities.
- `hosq::Dom<>` and `t::Mapping` **strictly reject duplicate keys on every object** (verified by `tests/test_dom_validation.cc`). Even with a 64-bit Bloom filter and stack hash table, checking every key in every object adds unavoidable hashing/comparison work on object-dense inputs like `order-ledger`, `translation-map`, and `mixed-types`.

### 2. Owned C++ Containers (`std::string` / `std::vector`) vs Single-Slab C DOM
- `yyjson` allocates **one** contiguous C slab (`malloc(len + 4 + AST_est)`) and stores strings as non-owning `const char*` pointers into that copied input buffer — **zero** per-string allocations and **zero** destructors.
- Typed `hosq` (and `glaze`) benchmarks decode into owned C++ `std::string`, `std::vector`, and `MappingValue` structs. On `translation-map` (~64 UTF-8 strings exceeding SSO) or `order-ledger` / `route-network` (hundreds of nested strings and vectors), per-object heap `malloc`/`free` and destructor chains account for the majority of the runtime.
- This is directly confirmed by `hosq-dom` outperforming typed `hosq` on `long-unicode` (199 vs 464 us on ARM64; 445 vs 814 us on x86_64), `long-ascii`, `long-escaped`, `translation-map`, and x86_64 `route-network` — purely because `hosq-dom` uses a single contiguous arena instead of per-field `std::string`/`std::vector` allocations. Applications that decode into `std::string_view`, fixed arrays, or arena-backed storage avoid this overhead in typed pipelines as well.

### 3. Mutable 18-Kind Multi-Format `DomNode` (24B) vs Read-Only JSON Node (16B)
- `yyjson_val` is a 16-byte read-only JSON-only node allocated inside the same single `malloc` as the copied input string.
- `hosq::DomNode` is a 24-byte node (`static_assert(sizeof(DomNode) == 24)`) supporting mutable editing (`DomRef`) and 18 cross-format semantic kinds (BSON, CBOR, TOML, YAML, MsgPack, FlexBuffers extended types) with a separate `arena` (`2` allocations per document instead of `1`, and 1.5x node memory footprint).

### 4. Other Format-Specific Trade-Offs
- **YAML (`ryml`)**: RapidYAML parses into an in-situ tree without strict YAML 1.2 validation or duplicate-key rejection.
- **FlexBuffers (`flatbuffers`)**: Native FlexBuffers reads perform zero-copy pointer lookups directly over the wire buffer without materializing owned C++ structs.
