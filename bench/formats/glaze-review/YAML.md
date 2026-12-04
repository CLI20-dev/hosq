# YAML
The [input](fixtures.py) uses a block sequence of maps and flow numeric
vectors. [The comparator](formats/yaml.hh) calls the HOSQ YAML reader/writer
and Glaze `read_yaml`/`write_yaml`. PyYAML checks the emitted values.
Indentation, quoting and the first key on a list item may differ between
writers. Timing includes output bytes, and the comparison does **not**
include anchors/aliases or merges. Glaze 9.1 and HOSQ's alias behaviors
or validation should not be inferred from this input. The Unicode profile
adds quoted strings containing non-ASCII characters and escapes, separately
from the plain ASCII path.
