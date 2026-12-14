#import "press.typ": *
#show: edition.with("02","JSON DOM construction","HOSQ • JSON DOM construction on bounded input")
#opener[02][JSON DOM construction on bounded input][HOSQ accepts exact-length byte spans while using wide loads to build a mutable document tree. We describe the memory bounds of the SIMD paths and isolate three sources of speedup on ARM64. A string index matters most on one mixed document, while repeated records support a separate specialization in native code.]

= 1   The cost of the last load
A parser wants to load a full vector. The caller has handed it a document that ends halfway through one. Who supplies the missing bytes? In HOSQ the answer depends on who owns the input, how much remains and what the parser has already established about the document.

== One result, two explanations to test
On the 631,515-byte Twitter document, HOSQ built an owned DOM in 128.7 µs. The nearest comparison below used a parser with reusable capacity and an already padded input. The HOSQ run had native code generation disabled.

#tab((1.05fr,1.7fr,.65fr),[Implementation],[Input and allocation policy],[Time (µs)],
[HOSQ],[Owned, JIT disabled],[128.69],
[simdjson 5.0.2],[Padded, parser reused],[160.41],
[yyjson 0.12.0],[Default flags, fresh document],[161.81])
#small[Table 1. Twitter, median time per document. All three values come from the same shuffled comparison. The timer stops before any traversal.]

A separate experiment turned off the indexed string path. The HOSQ median rose from 127.7 to 182.3 µs. On regular arrays of records, a different intervention mattered more. Removing adjacent-record recognition raised the time for 8,192 rows from 273.1 to 407.2 µs. Allowing the row JIT reduced the original time to 229.0 µs.

#note[WHAT THE NUMBERS CAN SUPPORT][A fast scan, a reusable object and a predictable record eliminate different work. The measurements separate those cases. They cover construction on one ARM64 system and exclude the cost of reading every decoded string.]
#foot[HOSQ technical paper 02   /   December 13 working tree. Pages 2–5 trace the implementation. Pages 6–7 give the comparison, controls and reproduction protocol.]

#next[02.1   /   REPRESENTATION][The work left after a scan]
Finding quotes and punctuation settles only a fraction of a DOM builder’s obligations. The caller expects a tree with typed numbers, key order, navigable children and text that stays valid for the lifetime of the document. Every one of those choices affects the cost of the scan.

== Sixteen bytes per node
#align(center)[
#table(columns:(1fr,1fr,1fr,1fr),align:center,stroke:thin,inset:6pt,
  [Kind and hints],[Next sibling],[Count or low bits],[Index or high bits],
  [0–3],[4–7],[8–11],[12–15])]
#small[Figure 1. Byte offsets in `DomNode`. The first word comprises an 8-bit kind, an 8-bit auxiliary field and 16 extra bits. Four slots occupy 64 bytes.]

The final eight bytes have different jobs. They can hold the bits of a scalar, locate string data, or describe a container. Child and sibling indices survive relocation of the node array. A key also occupies a slot. A flat object with six integer members therefore needs 13 slots, or 208 bytes, before accounting for the input arena and unused capacity.

== Where the three implementations spend work
In simdjson’s DOM implementation, stage one records structural offsets. Stage two builds the tape and decodes strings into destination storage. HOSQ’s stop bits answer a narrower question inside the grammar. A validated run can lead directly to a node referring to the input arena.

With flags zero, yyjson also allocates a private padded copy. Avoiding a caller padding requirement alone cannot explain a lead over yyjson. The meaningful differences to test include work fused into the copy and how much grammar processing an already validated object can skip.

== One string can have two costs
Plain text can refer to bytes already in the arena. When an escaped string is marked for deferred decoding, the parser validates its spelling and records the information needed to produce the decoded bytes. Access through `string_at` can materialize them in writable storage. That moves some work across the timing boundary.

The distinction is large enough to influence a library decision. A consumer that extracts one field from a huge response may leave most text untouched. A transcoder that visits every string pays for its contents. A benchmark for the latter must include that traversal.

#note[OWNERSHIP CONTRACT][A `string_view` gives HOSQ an input to copy. A writable pointer and a length can lend storage to the DOM. Keep borrowed bytes stable and exclusively available until the document releases them or compaction detaches them.]
#foot[Source  /  `include/hosq/dom.hh`, `DomNode` and `DomData::string_at`. Compare simdjson 5.0.2, `tape_builder_impl::visit_string`, and yyjson 0.12.0, `yyjson_read_opts`.]

#next[02.2   /   INPUT BOUNDS][Who supplies the padding?]
The public call accepts an exact byte span. Internally HOSQ sometimes creates padding, sometimes moves the final load backwards, and sometimes borrows a suffix for the duration of a probe. Each technique has a different proof that the load stays inside available storage.

#tab((1.02fr,1.85fr),[Route],[Where the last wide load can land],
[Owned copy],[The arena reserves 16 zero bytes beyond the copied range. Plain strings already have stable storage.],
[Small borrowed root],[At most 512 bytes after the opener fit in a local buffer with 16 extra bytes. Persistent offsets refer to caller storage.],
[Large borrowed root],[The bounded loop trims trailing whitespace and checks the matching root closer. That byte terminates digit runs. Wider reads still require sufficient space.],
[Bounded record probe],[With at least 64 bytes left, the probe saves the last 16 bytes and zeroes them. Its logical input ends before this suffix. Scope exit restores all 16 bytes.])

#small[Table 2. Storage guarantees for the direct DOM routes.]

== A 93-byte example
The NEON small-object index covers 64–512 bytes after the root opener. For 93 bytes, the first 64-byte scan covers offsets 0 through 63. A second scan starting at 64 would require 35 more bytes than the input provides.

Let $M(i)$ denote the mask obtained by inspecting 64 consecutive bytes starting at offset $i$. The two reads cover the following half-open intervals.

$ M(0) &quad [0,64), \
  M(29) &quad [29,93) = [29,64) union [64,93). $

The second scan repeats 35 bytes. A logical right shift by 35 removes their bits, leaving the 29 new positions in the low end of the word.

For a remainder $r$ between 1 and 63, the last load starts at $n - 64$ and its mask shifts by $64 - r$. No instruction needs to fetch caller byte $n$. Padding on a private mask word is a separate matter.

#foot[Source  /  `format/json/reader.hh`, `copy_dom_input`, `borrow_into`, `parse_in_place` and `read_record_prefix`. A failed prefix leaves the first unfinished row to the bounded loop. The temporary write explains why even unchanged final bytes require exclusive access.]

#next[02.3   /   SIMD][A bitmap of reasons to stop]
Inside a string, ordinary bytes can be skipped until a quote, a backslash or a byte needing special treatment appears. The small-object scan flags high bytes for the scalar path. The large indexed loop can do better because it checks UTF-8 while forming the bitmap.

For an input block $b_0, dots, b_(63)$, let $S$ be the set of stop bytes described above. In the indexed loop each block contributes one word

$ M = sum_(i=0)^63 2^i dot I(b_i in S). $

Here $I$ is one when its argument holds and zero otherwise. The four NEON vectors feed the UTF-8 check and bitmap construction. A set bit requests inspection. The grammar must still decide whether a particular quote closes a string.

A lookup loads the mask near the cursor, discards earlier bits and counts trailing zeros to find the next event. The grammar decides what the event means. In particular, a quote after an escape cannot close the string merely because its bit is set.

== A bit position is relative to the cursor
Suppose a lookup starts at offset 10 and the next set bits are at offsets 15 and 24. The containing byte starts at offset 8. Loading there and shifting right by two puts the two bits at positions 5 and 14. A trailing-zero count of five advances the cursor to 15. After handling the event the parser can reuse the same map.

== Two ways to pay for the index
On little-endian ARM with NEON, automatic whitespace selection and library support for `resize_and_overwrite`, the indexed route begins at 65,536 remaining bytes. For an eligible fresh owned document, the copy pass also emits the index. If $n$ bytes remain, the index takes $8 (floor(n/64) + 2)$ bytes. HOSQ caps this allocation at 128 KiB.

Borrowed input and larger copies can use an 8 KiB window. Its local map occupies 1 KiB plus two spare words. A refill takes the previous 16 input bytes into account so that a code point crossing a boundary is checked in context. The final partial block stages at most 63 bytes with a private zero tail. This lets the UTF-8 check detect a truncated final sequence.

== When a bitmap earns its space
The window is populated on demand. A range consumed by another validating path may need no window at all. Conversely, a long plain string may already be cheap to scan directly. Disabling the index on the long ASCII profile gave 159.6 µs against 166.8 µs in the reference build. The direction reverses on Twitter.

#foot[Source  /  `scan_stops`, `build_stops`, `StopWindow::find` and `parse_indexed`. The comparison disables the entire indexed route, including its object cache. It cannot measure a single NEON instruction in isolation.]

#next[02.4   /   SPECIALIZATION][Three strengths of repetition]
== 1    The bytes are identical
In the indexed loop, a closed object of at least 128 bytes can enter a 128-slot table. Samples and depth nominate a candidate. The parser checks available bytes, depth and node capacity, then the tail and the full byte sequence. Only exact equality permits relocation. The copy receives independent slots, adjusted sibling links and string offsets into the new occurrence.

Full comparisons draw from a budget initially four times the remaining input size. After 64 consecutive misses at a depth, probing there stops. These limits matter when near-identical objects share long prefixes.

== 2    Only the record shape repeats
A completed object in an array can supply a plan for one to eight short keys and supported value shapes. The next row still has to match. Its numbers are read anew. A permitted permutation can decode fields in a stable order while writing siblings in wire order. An unfinished row returns to general parsing.

== 3    The shape persists long enough to generate code
For the ordered scalar kernel, four to eight fields can qualify. After 16 training rows, the row gate requires at least 65,536 bytes left and predicts at least 1,024 more rows using the observed average width. The generated code can embed expected key bytes and test short constant spellings including their delimiter.

If $b$ bytes covered the training rows and $r$ bytes remain, the test is

$ r >= 65536 quad "and" quad 16 r >= 1024 b. $

The second inequality compares the remaining byte count with an extrapolation of observed row width. It does not count records in advance.

Generated code receives input and output addresses at invocation. It writes candidate nodes into spare slots. The caller advances the cursor and publishes links only after success. A 48-byte tail margin limits row probes. Eight successive misses stop further calls through that kernel.

#note[OTHER KERNELS][A separate key kernel recognizes frequent quoted names followed by a colon. On ARM64 another kernel handles fixed-width printable ASCII strings in arrays. The row counter in this study measures neither of these.]
#foot[Source  /  `RepeatedObjects` and `read_fixed_records` in `reader.hh`, plus `dom_row_jit.hh`, `dom_key_jit.hh`, `dom_array_jit.hh` and `dom_code_page.hh` under `format/json/detail/`. Native support requires a compatible platform, build and reader policy.]

#next[02.5   /   EXPERIMENT][Which shortcut changed the result?]
We built three variants from the same header snapshot. Each disables one route. The two timing columns below use the same HOSQ implementation with native code generation forbidden or allowed. The traces come from a separate executable that counts successful calls to `DomRowJit::try_row` during a single read.

#tab((1.5fr,.8fr,.8fr,1fr),[Input],[JIT off],[Allowed],[Native rows],
[64 short records],[2.207],[2.203],[0],
[8,192 short records],[273.1],[229.0],[8,174],
[Twitter],[127.7],[126.3],[0],
[GeoNames],[696.1],[713.8],[11,373])
#small[Table 3. Reference run, µs per document. The synthetic records contain six integer fields in a fixed order. Every row has a distinct sensor number.]

== A regular array
#tab((1.6fr,.9fr,.9fr),[Record handling],[Time (µs)],[Time per row],
[General object traversal],[407.2],[49.7 ns],
[Adjacent records],[273.1],[33.3 ns],
[Adjacent records and JIT],[229.0],[28.0 ns])

#small[Table 4. The same 8,192 records, with a median per-row cost derived from each document time.]

The large drop occurs before native code runs. Record recognition removes about 134 µs. Enabling native specialization saves another 44 µs, about 16% of the remaining time. On GeoNames the kernel also ran, yet the enabled median was higher. A hit count alone cannot establish a speedup.

== A less regular document
On Twitter, disabling exact object reuse increased time from 127.7 to 141.1 µs. Disabling the indexed route raised it to 182.3 µs, above both comparison times in that build (157.4 and 157.6 µs). The two effects overlap because the index enables reuse. Adding the deltas would count some work twice.

On the six-field synthetic data, the record path alone also changes the ordering against yyjson 0.5.1. Its medians were 283.0 µs in the reference run and 290.1 µs in the no-records run. HOSQ goes from slightly ahead to clearly behind.

#foot[Evidence  /  `ablation.csv` and `trace.txt`. These separately compiled runs use the original comparison harness with yyjson 0.5.1. Page 7 reports a separate run with 0.12.0. Code layout and system load can shift between builds. Small differences are descriptive only.]

#next[02.6   /   COMPARISON][Where the lead changes hands]
#tab((1.5fr,.88fr,.95fr,.89fr,.88fr),[Input],[Owned],[Borrowed],[simdjson],[yyjson],
[Service config],[0.141],[0.142],[*0.120*],[0.178],
[Station window],[*21.87*],[22.17],[36.53],[25.58],
[Order ledger],[17.14],[*14.86*],[21.53],[20.63],
[Translation map],[0.526],[*0.524*],[0.736],[0.613],
[Route network],[4.391],[*4.252*],[5.070],[5.086],
[Natural Earth],[910.15],[*893.85*],[1426.79],[958.92],
[GeoNames],[709.47],[*671.20*],[1067.06],[1006.44],
[Twitter],[*128.69*],[129.81],[160.41],[161.81],
[Long ASCII],[161.52],[*129.66*],[372.53],[506.32],
[Mixed types],[54.79],[52.62],[72.28],[*50.63*],
[Sparse short],[31.30],[30.67],[39.17],[*30.26*])
#small[Table 5. µs per document, lower is better. First seven rows form the standard set. Other rows are selected controls. Both HOSQ modes disable JIT. simdjson 5.0.2 reuses its parser with preallocated padding. yyjson 0.12.0 uses default flags and frees each tree.]

On the seven standard inputs, geometric means of competitor time divided by owned HOSQ time were *1.315× for simdjson* and *1.200× for yyjson*. The 14-input set adds seven string and record profiles. The ratios rise to 1.454× and 1.312×. Twitter enters neither aggregate. Giving each file equal weight makes these ratios a workload choice, not a throughput forecast.

== Protocol and limits
macOS 27.2.1 arm64, Clang 23.1.5 targeting Apple M3, C++23, `-O3 -DNDEBUG -mcpu=native`. Each file gets a process. After warmup the harness shuffles eight variants in each of 15 blocks. We report medians of block means including fresh document destruction. Thread-local JIT pages may survive warmup.

The runner compares serialized trees with each input outside timing. Inputs have unique keys. HOSQ uses its default duplicate policy. The checks ignore object order and numeric spelling. They establish agreement on these fixtures. They cannot establish equivalent behavior on every JSON document.

#foot[Reproduce  /  See `README.md`, `current.csv` and `summary.py` beside this paper. Choose a run that includes string access, cold startup or duplicate rejection if those costs matter in your application.]
