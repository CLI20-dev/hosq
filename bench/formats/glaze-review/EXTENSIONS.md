# Pipeline extension inventory

The performance changes do not require application schemas to use new wrapper types.

| Extension boundary | Added behavior |
|---|---|
| `DecodeArraySizeHint<R, Element>` (new) | CBOR and MessagePack can supply a bounded, non-consuming reserve hint to `Collect`. The hint cannot replace element validation. |
| `EntryInput<R>::prepare_document<T>` (new optional member) | TOML can prepare a schema-aware cursor for eligible flat documents. If the backend declines, ordinary initialization and decoding continue. |
| `EntryInput<R>` (existing) | BSON, CBOR, MessagePack, FlexBuffers and YAML add direct typed value and ordered-field routes where the wire and schema allow them. Other orders continue through the ordinary path. TOML adds flat collections and direct assignment of validated string spans. |
| `DecodeSemanticScalar<toml::Reader<...>>` | Typed integer array decoding uses a local cursor where possible; irregular syntax and unsupported cases retain the fallback. |
| `EncodePipeline<W, Pipeline<Step>>` for semantic writers | Eligible read-only typed numeric vectors call backend `write_number_array` in BSON, CBOR, MessagePack, FlexBuffers, TOML and YAML. Custom pipelines stay on their original route. |
| `EncodePipeline<json::CompactWriter<...>, Pipeline<Step>>` (existing) | Typed integer vectors and compatible scalar fields can share the record output cursor; custom field pipelines retain their semantics. |

Tape layout, byte-copy elimination and numeric conversion changes within these paths are implementation changes, not additional extension points.
