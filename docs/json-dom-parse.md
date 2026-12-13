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
  Q -->|yes| W{"wide_sample selects indexed copy?"}
  Q -->|no| F["Reader tokens and DOM capture"]
  B --> T{"Direct root and safe final byte?"}
  T -->|yes| U["Use caller bytes with bounds checks"]
  T -->|no| G["Bounded tokens and borrowed tree"]
  W -->|no| C["copy_dom_input · own bytes + 16 zero bytes"]
  W -->|yes| D["copy_stops · own bytes, validate UTF-8 and mark stops"]
  C --> R["run · writable input"]
  U --> R
  R --> M{"String map accepted?"}
  M -->|no| L["run_loop · Direct"]
  D -->|valid UTF-8| V["run_dense → run_loop · ValidatedIndex"]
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
  class D,V dense
```

* The ordinary copy and in-situ routes meet in `run`. The copy provides its
  own padding. The borrowed document requires stable, exclusively available
  writable bytes until destruction or compaction. A caller need not add padding.
* The direct route needs an object or array root, enabled fast paths, a
  positive depth limit, round-to-nearest and input below 2 GiB. The ordinary
  borrowed loop needs a terminating delimiter or JSON whitespace at the end.
  Scalars and other misses can still succeed through the token reader.
* With automatic whitespace selection, little-endian ARM NEON and
  `resize_and_overwrite`, the owned route can use an index. After the root
  opener at least 65,536 bytes must remain. Two of four windows must suggest
  more than eight members between braces. This hint only selects a loop.
  The copy produces one bit per byte for quotes, backslashes, controls and DEL.
  String escapes and JSON syntax are still checked by the parser.
* The diagram groups direct failures, including invalid syntax inside a loop,
  with end checks. Owned capture can retry the ordinary copied loop before
  building from tokens. Borrowed failures use a bounded diagnostic replay.
  No failed speculative tree is published.

## Inside the two loops

```mermaid
flowchart TD
  L["Select pretty or compact whitespace handling"] --> P{"Current container"}
  P -->|object member| K["Read key, reject decoded duplicates, require colon"]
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

**Key checks.** In the indexed loop, depths 0–9 use a 512-slot row through
member 256, then spill. Other objects start with a filter and exact comparison
for up to eight keys, then promote to a hash table. An escaped key switches
its object to decoded equality, including earlier keys. Tables are scoped to
the open object. A hash collision alone never establishes equality.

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
The indexed loop probes only adjacent compact rows after an object of at
most eight members. Unfinished rows stay with the general loop. Exact
object reuse works with JIT disabled.
