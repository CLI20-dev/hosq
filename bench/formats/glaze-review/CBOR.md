# CBOR
The [independent generator](fixtures.py) uses cbor2 and writes definite
ordinary arrays, not RFC 8746 typed-array tags. [Reading](compare.cc) uses
the stock Glaze `std::vector` destination and HOSQ's CBOR reader on the
same complete wire. [Writing](compare.cc) uses Glaze's vector-backed
`OrdinaryCborArray` facade to suppress automatic packed-array encoding;
HOSQ uses `cbor::Writer<>`. This measures ordinary array **semantics**;
float widths may still differ. See emitted bytes and independent EOS/value
checks. There is no claim about the speed of Glaze's packed default.
