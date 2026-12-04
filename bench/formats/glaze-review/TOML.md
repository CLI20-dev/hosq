# TOML

The [fixture generator](fixtures.py) writes both arrays of tables and inline
tables from the same logical records. Each reader receives the same TOML
bytes for each case. Both sample shapes contain owned strings and
variable-length integer arrays.

The [C++ adapter](formats/toml.hh) puts the HOSQ and Glaze read/write entry
points side by side. The writer benchmark does not time input parsing.
Writers receive the same values and may use different syntax or formatting;
independent verification compares the decoded values. Fresh and reused
output buffers are measured separately.
