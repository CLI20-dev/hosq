# Independent benchmark audit (GPT-6.2 Astra)

1. **The old comparison could not establish a write win.** Its single source
   only reads and its timed loop resets both owned destinations. The old
   per-format write trials used different workloads/buffers and are labeled
   separately. The common runner now measures read, fresh write, and
   equally reserved write on the same data.
2. **Equal values and equal validation are different questions.** The
   former handoff's additive checksum from the unrelated ecosystem suite
   cannot detect changed string contents or reordered integer vectors.
   This runner checks every field and validates writer output with independent
   parsers. Default versus complete-frame binary behavior, duplicate keys,
   malformed UTF-8, truncation, unknown/missing fields, signed overflow and
   equivalent integer-width encodings are separate observations.
3. **CBOR's default packed format differs.** Use the normal Glaze vector
   reader on ordinary common bytes. For ordinary array output use a
   vector-backed facade without `data()`. A separate row measures Glaze's
   stock packed writer against HOSQ's ordinary writer on the same values.
   FlexBuffers is not BEVE; no Glaze timing is reported for it.
4. **A single favorable fixture is not enough.** Include separate sizes,
   shape/order profiles, independently chosen 64-bit values and malformed
   controls. Record exact sources and keep negative or inconclusive rows.
   Balance library order and repeat in separate processes; report paired
   medians and not a p95 of individual calls. Treat results from different
   source snapshots as different rows.
5. **TOML AoT vs inline must stay split.** In the inspected Glaze v9.1.0
   AoT path the assignment map's child search scans prior entries for each
   fresh table-array index. That explains why relative throughput can
   change sharply as the document grows. See the [upstream reader](https://github.com/stephenberry/glaze/blob/v9.1.0/include/glaze/toml/read.hpp)
   and the two distinct TOML inputs, not a blanket TOML comparison.

Still outside this claim: warm-object reuse with equivalent update semantics,
cold startup/disk IO, another real-world schema, all compiler/CPU families,
and an exhaustive standards conformance comparison. If one parser does
extra validation, do not silently remove it; identify the verified behavior
difference before attributing an elapsed-time gap to it.
