# FlexBuffers
**Not compared to Glaze.** Its BEVE API uses a different wire format.
The [ecosystem benchmark](../bench_flexbuffers.cc) pairs HOSQ with Google's
FlexBuffers implementation and uses the [shared 512-row workload](../workload.hh).
In that benchmark the reference reader uses field-access APIs; a full
competing wire validator is not run by default. Do not call this a
validation-equivalent performance result.

For the old HOSQ-only variable-length trial see [source](legacy/flex-profile.cpp)
and [raw results](legacy/flex-bulk-bench.csv). It compares HOSQ before
and after signed integer widening on identical fixture bytes, not HOSQ
versus Glaze.
