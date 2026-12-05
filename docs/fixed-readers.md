# Fixed Reader storage

MessagePack, CBOR, BSON, and FlexBuffers take a frame storage policy as the
second template argument. JSON takes it after the existing padding and
whitespace policies. Each also provides a `ZeroAllocReader<MaxDepth>` alias:

```cpp
using Reader = hosq::msgpack::Reader<16, hosq::FrameStorage::fixed>;
// Same type: hosq::msgpack::ZeroAllocReader<16>
```

Reader frames and their checkpoint copies have inline capacity for the named
maximum depth. Going deeper returns an error without heap fallback. The fixed
Reader path also omits the allocating, reconstructed error path, retaining the
error code, byte offset and static detail. A fixed Reader does not change the
allocation behavior of the requested output types or user-defined pipelines.
Use allocation-free output storage to make the full parse allocation-free.

MessagePack and CBOR frames pack the remaining token count and container flags
into one 64-bit word. BSON and FlexBuffers use their own frame layout. There
is no 4 GiB input limit. JSON already stores traversal frames inline; fixed
mode also snapshots them inline and matches escaped schema keys without
allocating a temporary string.

TOML and YAML do not expose a fixed Reader yet. Depth alone does not bound
their indexing, event buffering, or text processing.
