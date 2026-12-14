# How the JSON reader builds a DOM

[Document](document.md) prepares the input. The [JSON reader](../include/hosq/format/json/reader.hh)
chooses a loop after `parse<json::Reader<>>(doc)` starts.

## Input and ownership

```mermaid
flowchart TD
  I["Document of Dom"] --> O["assign / read · owned, 64 zero bytes"]
  I --> B["borrow · writable span"]
  O --> P["parse · consume prepared input"]
  B --> P
  P --> T{"Direct object or array eligible?"}
  T -->|no| G["Token reader and DOM capture"]
  T -->|yes| C{"Document padding available?"}
  C -->|yes| D["Parse resident bytes"]
  C -->|no| H["Bounded reads or small stack scratch"]
  H --> D
  D --> U{"Use window index?"}
  U -->|yes| J["parse_indexed · validate windows on demand"]
  U -->|no| M{"String map accepted?"}
  M -->|no| L["run_loop · Direct or SmallIndex"]
  M -->|yes| E["Check root end and trailing whitespace"]
  L --> E
  J --> E
  E -->|success| V["Mutable DOM backed by document or loan"]
  E -. miss .-> G
  G -->|success| V
  G -->|invalid| X["Return diagnostic and reset document"]
```

* The normal owned path prepares padding once and calls `borrow_into<true>`
  on the document's storage. It does not copy the wire again. Caller-owned
  writable spans require no padding. Keep a loan stable and exclusive until
  reset, compaction or destruction.
* The direct path needs an object or array, enabled fast paths, a positive
  depth limit, round-to-nearest and fewer than 2 GiB. On unpadded input the
  bounded loop checks the final delimiter. Up to 512 bytes after the opener
  can use padded stack scratch with offsets into the original bytes.
* On little-endian NEON builds with `resize_and_overwrite` and automatic
  whitespace handling, the window path starts at 65,536 bytes after the
  opener. For padded input the estimated index must fit the 128 KiB cap.
  A window marks quotes, escapes, controls and DEL and validates UTF-8.
  It can skip ranges consumed by exact object comparisons.
* Independent DOM capture (such as a typed subtree) can instead copy and
  build a full stop bitmap in one pass where supported and selected by
  `prefer_index`. This work is separate from `Document::assign`.
* A failed direct attempt can retry token capture. No failed speculative
  tree is published.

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

**Key checks.** DOM parsing and `decode::dom` preserve repeated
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
