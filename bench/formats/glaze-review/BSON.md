# BSON
The [fixture generator](fixtures.py) uses PyMongo's BSON codec; input keys
are shuffled for the legacy/wide profiles and array indices are proper BSON
string keys. The [same-wire reader](formats/bson.hh) uses
`hosq::bson::Reader<>` versus `glz::read_bson` plus full consumption.
Writers use `hosq::bson::Writer<>` and `glz::write_bson` on the same
typed values. Compare actual bytes and checksums per fixture. HOSQ's short
int32 array specialization checks canonical BSON array index spelling;
do not assume the other implementation enforces that rule. The wide64
data also tests int32 vs int64 on the wire, with int64 destinations on
both sides.
