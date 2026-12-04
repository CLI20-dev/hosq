# CBOR
The [independent generator](fixtures.py) uses cbor2 and writes definite
ordinary arrays, not RFC 8746 typed-array tags. [Reading](formats/cbor.hh) uses
the stock Glaze `std::vector` destination and HOSQ's CBOR reader on the
same complete wire. [Writing](formats/cbor.hh) uses Glaze's vector-backed
`OrdinaryCborArray` facade to suppress automatic packed-array encoding;
HOSQ uses `cbor::Writer<>`. This measures ordinary array **semantics**;
float widths may still differ. See emitted bytes and independent EOS/value
checks. The separate stock Glaze packed writer row changes the output wire,
not the shared read input. It is a default-versus-default comparison, not
same-wire timing or packed-array read timing.
