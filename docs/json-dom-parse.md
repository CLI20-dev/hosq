# How the JSON reader builds a DOM

Start at the two [parse overloads](../include/hosq/hosq.hh). Both use the
[JSON reader](../include/hosq/format/json/reader.hh). Input ownership and
the choice of parser loop are separate decisions.

## Input and ownership

```mermaid
flowchart TD
  I["parse with json::Reader"] --> O["Copy · string_view"]
  I --> B["In situ · writable buffer and size"]
  O --> Q{"Direct root eligible?"}
  Q -->|yes| W{"64 KiB or more and bitmap fits?"}
  Q -->|no| F["Reader tokens and DOM capture"]
  B --> T{"Direct root and safe input bounds?"}
  T -->|yes| B1{"Small scratch or final root delimiter present?"}
  B1 -->|yes| U{"At least 64 KiB after opener?"}
  B1 -->|no| G
  U -->|yes| J["Start with an empty StopWindow"]
  U -->|no| H["Read bounded bytes or use small scratch"]
  T -->|no| G["Bounded tokens and borrowed tree"]
  W -->|no| C["copy_dom_input · own bytes + 16 zero bytes"]
  W -->|yes| D["build_stops · copy and index in one scan"]
  C -->|below 64 KiB| R["run · writable input"]
  C -->|larger copy| Z{"Final root delimiter present?"}
  Z -->|yes| U
  Z -->|no| F
  H --> R
  R --> M{"String map accepted?"}
  M -->|no| L["run_loop · Direct or SmallIndex"]
  D -->|valid UTF-8| V["parse_indexed → run_loop · ValidatedIndex"]
  J --> V
  M -->|yes| E["Require only whitespace after the root"]
  L --> E
  V --> E
  E -->|success| P["Publish complete DOM"]
  F -->|success| P
  G -->|success| P
  D -. failure .-> F
  E -. owned miss .-> F
  E -. borrowed miss .-> G
  F -->|invalid| X["Return diagnostic and keep the previous DOM"]
  G -->|invalid| X
  classDef dense fill:#ddf6ef,stroke:#16816f,color:#123f3a
  class D,J,V dense
```

* The ordinary copy and in-situ routes meet in `parse_in_place`. The copy provides its
  own padding. The borrowed document requires stable, exclusively available
  writable bytes until destruction or compaction. A caller need not add padding.
* The direct route needs an object or array root, enabled fast paths, a
  positive depth limit, round-to-nearest and input below 2 GiB. The bounded
  loop checks the expected last delimiter after excluding JSON whitespace.
  With at most 512 bytes after the opener, the borrowed path can scan
  padded stack scratch while keeping all string offsets in caller storage.
  Scalars and other misses can still succeed through the token reader.
* With automatic whitespace selection, little-endian ARM NEON and
  `resize_and_overwrite`, the indexed loop starts at 65,536 bytes after
  the opener. The parser does not sample object widths. For a fresh owned
  destination, Copy builds a bitmap while copying when the bitmap including
  padding fits in 128 KiB. This bounds the extra storage in the owned arena.
* Larger copies, already copied buffers and in-situ inputs use the same
  bounded loop for indexed parsing. When a string needs a new 8 KiB window,
  the reader checks UTF-8 and marks quotes, backslashes, controls and DEL in a 1 KiB
  bitmap on the stack, with 16 bytes of bitmap padding. The preceding 16
  input bytes provide context for split code points. At most 63 trailing
  input bytes need staging. Neither caller padding nor a document-sized
  temporary allocation is required for these lookups.
* The window can skip ranges already consumed by exact object comparisons
  or other validating paths. On dense strings it may still scan every
  window. The grammar also reads input bytes, so this single forward pass
  does not imply a single load of each byte.
* The diagram groups direct failures, including invalid syntax inside a loop,
  with end checks. Owned capture can retry the ordinary copied loop before
  building from tokens. Borrowed failures use a bounded diagnostic replay.
  No failed speculative tree is published.

## Inside the two loops

```mermaid
flowchart TD
  L["Select pretty or compact whitespace handling"] --> P{"Current container"}
  P -->|object member| K["Read key, optionally check uniqueness, require colon"]
  P -->|array item| A["Try digit runs, integer arrays or short string runs"]
  K --> V{"Value"}
  A -->|ordinary item| V
  A -->|run consumed| S["Handle separator or end of container"]
  V -->|scalar| N["Validate and emit typed node"]
  V -->|object| H{"Indexed loop and exact object hit?"}
  H -->|yes| R["Copy nodes and relocate links and byte offsets"]
  H -->|no| D["Save parent and enter child"]
  V -->|array| Y{"Short decimal array accepted?"}
  Y -->|no| D
  Y -->|yes| S
  D --> P
  N --> S
  R --> S
  P -->|empty| C["Close container and finalize links"]
  S -->|comma| P
  S -->|close| C
  C -->|root| E["Check document end"]
  C -->|child| B["Remember eligible object and restore parent"]
  B -->|object in array| F["Try adjacent complete records"]
  B -->|other| S
  F -->|resume at first unconsumed separator| S
  classDef reuse fill:#ddf6ef,stroke:#16816f,color:#123f3a
  class H,R,B reuse
```

**Separators.** The bounded in-situ loop uses the final closing brace or bracket
as a readable last byte. A scalar, colon, comma or whitespace run cannot consume that byte.
A child that consumes it leaves no delimiter for its parent and fails the
fast path. Single-byte reads can therefore rely on a readable last byte.
The grammar still checks nesting and complete consumption. In the bounded indexed loop,
an eight-byte indentation check after a newline also covers the smaller loads within that
block. Short tails use bounded whitespace handling.

**Key checks.** Both `parse` overloads and `decode::dom` preserve repeated
JSON members by default. The duplicate table and its probes compile out.
Use `json::Reader<json::enable<json::check_duplication>>` to reject duplicates,
including escape-equivalent names. This also covers typed fields and skipped
subtrees through a per-object set on the checked token reader. The direct parser
uses one table per active object depth. Each four-byte slot stores a key
node index. A slot at or before the current object belongs to an earlier
sibling or is empty. The table starts with 32 slots and doubles at half
occupancy. After a hash collision, compare lengths and decoded bytes and
continue probing if unequal. The checked token reader handles diagnostic fallback.

**Repeated objects.** Only the indexed loop keeps `RepeatedObjects`. A closed
non-root object of at least 128 bytes can populate one of 128 slots in this
parse. Two samples and depth choose a slot. The remaining depth limit,
available bytes, spare node capacity and a comparison budget guard the copy.
After a tail check, every byte through the closing brace must match. The
budget charges the entire requested length of each full comparison and
starts at four times the remaining input length. At 64 consecutive misses
probing stops at that depth. A miss leaves the cursor at the opening brace.

A hit creates independent nodes. String offsets point into the new occurrence,
numeric bits stay intact, and the parent still checks the delimiter. The
reader validates escapes during parsing and can materialize decoded bytes
on first access. See the [reuse tests](../tests/json/test_dom_reuse.cc).

**Adjacent records.** After returning from an object to an array,
`read_records` can derive a fixed plan from 1–8 short plain keys and supported
value shapes. It checks each new row and parses its values. Some layouts
allow permutations or optional native kernels when built and enabled.
The indexed loop probes after a comma following an object of at most eight
members. Compact input also needs an immediately adjacent opening brace.
Unfinished rows stay with the general loop. Exact object reuse works with
JIT disabled. Only the bounded record probe saves
and temporarily zeroes the last 16 bytes of its range for wide loads.
It restores those bytes before the ordinary loop resumes.
