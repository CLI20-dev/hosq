# MessagePack

The [fixture generator](fixtures.py) writes a single MessagePack map with
variable-length integer arrays. The [C++ adapter](formats/msgpack.hh) gives
both readers the same bytes and both writers the same typed values. Valid
wire encodings can differ; verify outputs by decoding the complete document.
The benchmark does not claim that all malformed inputs have identical
acceptance in both libraries.
