# Read and write benchmarks

In [JSON / station-window](json/station-window/), the `for (auto _ : state)`
loops in [main.cc](json/station-window/main.cc) show what is timed.
Follow `read_target` and `write_target` into [bench_hosq.hh](json/station-window/bench_hosq.hh)
or [bench_glaze.hh](json/station-window/bench_glaze.hh). Each iteration creates
and destroys a fresh result or output buffer. Model preparation and correctness
checks run before timing.

[JSON](json/) · [BSON](bson/) · [CBOR](cbor/) · [MessagePack](msgpack/) · [FlexBuffers](flexbuffers/) · [TOML](toml/) · [YAML](yaml/)

## Run benchmarks

Install Nix and Make. Setup builds [locked dependencies](support/dependencies.lock)
for the host CPU, prepares 98 inputs and builds the [HOSQ CLI](run.cc).

```sh
cd bench
./setup.sh
./run --help
./run --list
./run json/station-window
./run json/all
./run all
```

Use `--build-only` to compile without measuring. Both `./run` and `make`
call setup automatically and reuse the local build. No shell activation is needed.

Run `./setup.sh --clear` to remove downloaded sources, caches, build outputs
and generated links. It keeps your case inputs. Run `./setup.sh` to rebuild.

## Run one case

```sh
cd json/station-window   # from bench/
make
./main
```

Edit `station-window.json` and run `./main` again. Keep the schema unchanged.
Git ignores local inputs. Move the file aside and run `make` to restore it.
A single case uses the local file. Suites use the verified inputs.

## Compare key order and UTF-8 validation

From `bench/`, pass Google Benchmark flags after `--`.

```sh
./run json/station-window --order ordered -- --benchmark_filter='/read-fresh/hosq-dom'
./run json/station-window --seed 42 -- --benchmark_filter='/read-fresh/hosq-dom'
```

Each command runs the same DOM read with UTF-8 checks on (`hosq-dom`) and
off (`hosq-dom-trusted`). Without either setting the runner uses the file as
written. [Generate both layouts across all seven formats](support/README.md#key-order).

## Benchmark inputs

Each format runs the same 14 workloads. [Generate and verify all 98 inputs](support/README.md#benchmark-inputs)
or [browse compact and pretty JSON examples](reference/).

| Group | Cases | Examples |
|---|---:|---|
| [Document schemas](support/README.md#document-workloads) | 5 | Service configuration, orders, routes |
| [Geographic data](support/README.md#large-json-documents) | 2 | Polygons and city records |
| [Controlled profiles](support/README.md#controlled-profiles) | 7 | Array sizes, escaping, Unicode |

### Large JSON documents

[Natural Earth and GeoNames](support/README.md#large-json-documents) are the
sources for all seven formats. See the linked section for licenses and transformations.

## Results and studies

- [Interactive results](../docs/benchmarks/index.html) · [Median times](../docs/benchmarks/data/summary.csv)
- [Run the suite, compare validation policies and publish results](tools/README.md)
- [Measure lookup and aggregation on an existing DOM](dom/)
- [Field selection, parser reuse, JIT, compile time and revision comparisons](studies/README.md)
