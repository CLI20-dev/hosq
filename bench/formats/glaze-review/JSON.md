# JSON
The [fixture generator](fixtures.py) emits an independent UTF-8 object with
`rows` and `version`. The original ASCII profile is minified and shuffled;
the Unicode profile adds escapes without changing the C++ destination shape.
The [exact comparator](formats/json.hh) uses `hosq::json::FastReader<>` and
`CompactWriter<>`, and Glaze `glz::read<JsonReadOpts{}>` and `write_json`.
The reader option verifies trailing whitespace. Writers may spell integral
doubles differently. Independent output verification compares full values,
not a comparison limited to lengths or a checksum.
