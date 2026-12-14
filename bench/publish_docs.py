"""Publish a bench/report.py run as static, per-operation benchmark pages."""

import argparse
import csv
import gzip
import io
import json
import math
import os
import re
import shutil
from html import escape
from pathlib import Path

from report import REFERENCES, UNITS, labels_for, supported

BENCH = Path(__file__).resolve().parent
INPUTS = Path(os.environ.get("HOSQ_BENCH_READ_DIR", BENCH.parent / "build/read"))
SITE = BENCH.parent / "docs" / "benchmarks"
REPO = "https://github.com/CLI20-dev/hosq"
SCHEMAS = {
    "service-config": "A small service configuration with a listener, retry policy and two origins.",
    "station-window": "Three columns of 2,048 measurements share a station identifier and a sampling interval.",
    "order-ledger": "128 orders contain zero to eight line items each, with quantities and integer prices.",
    "translation-map": "A locale and fallback accompany a dictionary of 64 dotted message keys and Japanese translations.",
    "route-network": "96 stops with coordinates and 24 routes form two collections linked by stop codes.",
}
PROFILES = {
    "mixed-types": "Strings, booleans, integers, floats and short numeric arrays.",
    "sparse-short": "Mostly empty numeric arrays, with up to four short integers in the nonempty score arrays.",
    "long-mixed64": "Every eighth record contains 128–384 integers, including values near the signed 64-bit limits.",
    "escaped-text": "Short strings combine UTF-8 text, quotation marks and backslashes.",
    "long-ascii": "Each record contains a 4 KiB ASCII string.",
    "long-escaped": "Each 4 KiB string contains a quote, backslash or newline every 77 bytes.",
    "long-unicode": "Each record contains about 4 KiB of multilingual library notices, assembled from complete passages.",
}
REAL_JSON = {
    "natural-earth": "Natural Earth land polygons with 60,636 coordinate pairs in 1,419 features.",
    "geonames": "GeoNames records for 12,415 cities with local and ASCII names, coordinates and population.",
}
CASES = {**SCHEMAS, **REAL_JSON, **PROFILES}
FORMATS = {"json": "JSON", "toml": "TOML", "yaml": "YAML", "msgpack": "MessagePack",
           "cbor": "CBOR", "bson": "BSON", "flexbuffers": "FlexBuffers"}
NAMES = {"hosq": "HOSQ typed", "hosq-dom": "HOSQ DOM", "glaze": "Glaze typed",
         "glaze-generic": "Glaze generic", "reference": "Per-format library", "yyjson": "yyjson",
         "yyjson-typed": "yyjson + C++"}
READ_TYPES = {"hosq": "HosqDocument", "hosq-dom": "hosq::Dom", "glaze": "GlazeDocument",
              "glaze-generic": "glz::generic_u64", "yyjson": "yyjson_doc"}
WRITE_TYPES = {**READ_TYPES, "hosq": "HosqDoc", "glaze": "PlainDoc", "reference": "PlainDoc"}
REFERENCE_READ_TYPES = {"json": "nlohmann::json", "toml": "toml::table", "yaml": "ryml::Tree",
                        "msgpack": "msgpack::object_handle", "cbor": "CborDocument",
                        "bson": "BsonView", "flexbuffers": "flexbuffers::Reference"}


def formats_for(case):
    return {"json": FORMATS["json"]} if case in REAL_JSON else FORMATS


def library_name(library):
    return {"nlohmann-json": "nlohmann/json", "flatbuffers": "FlatBuffers"}.get(library, library)


def time_precision(values, fmt):
    fastest = min(value for (key, _), value in values.items() if key == fmt)
    if fastest < 1:
        return 3
    return 2 if fastest < 10 else 1


def benchmark_nav(active_case, active_op):
    current = ' aria-current="page"'
    profiles = []
    for case in CASES:
        routes = []
        for op in ("read", "write"):
            selected = current if (case, op) == (active_case, active_op) else ""
            routes.append(f'<a href="{case}-{op}.html" aria-label="{op.title()} {case}"{selected}>{op.title()}</a>')
        first_profile = ' class="profile-start"' if case == next(iter(PROFILES)) else ""
        profiles.append(f'<li{first_profile}><span>{case}</span>{"".join(routes)}</li>')
    return (f'<a href="index.html"{current if active_case is None else ""}>Benchmarks</a>'
            f'<ul class="bench-tree">{"".join(profiles)}</ul>')


def page(title, body, outline, case=None, op=None):
    links = "\n".join(f'<li><a href="#{anchor}">{label}</a></li>' for anchor, label in outline)
    return f'''<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>{title} · HOSQ benchmarks</title>
  <link rel="stylesheet" href="../stylesheets/hosq.css">
</head>
<body>
  <a class="skip" href="#content">Skip to content</a>
  <header class="masthead"><div class="mast-inner">
    <a class="brand" href="../index.html"><span class="mark" aria-hidden="true"></span>HOSQ</a>
    <a class="doc-link" href="../index.html">Documentation</a>
    <a class="repo" href="{REPO}">GitHub <span aria-hidden="true">↗</span></a>
  </div></header>
  <div class="shell">
    <nav class="rail" aria-label="Documentation">
      <p class="nav-label">Documentation</p>
      <ul><li><a href="../index.html">Overview</a></li>
          <li><a href="../getting-started.html">Getting started</a></li>
          <li><a href="../dom.html">DOM guide</a></li>
          <li><a href="../api.html">Basic API and types</a></li>
          <li><a href="../pipelines.html">Pipeline reference</a></li>
          <li>{benchmark_nav(case, op)}</li></ul>
    </nav>
    <main id="content">
{body}
    </main>
    <aside class="outline"><nav aria-label="On this page"><p class="nav-label">On this page</p>
      <ul>{links}</ul>
    </nav></aside>
  </div>
</body>
</html>
'''


def catalog(conditions, seeds, reps, min_time):
    entries = {}
    for case, desc in CASES.items():
        routes = "".join(f'<a aria-label="{op.title()} {case}" href="{case}-{op}.html">{op.title()}</a>'
                         for op in ("read", "write"))
        entries[case] = (f'<li><div><strong>{case}</strong><span>{desc}</span></div>'
                       f'<div class="case-links">{routes}</div></li>')
    body = f'''<h1>Format benchmarks</h1>
<p class="lead">Choose an input profile and an operation to compare HOSQ, Glaze and format-specific libraries across seven wire formats.</p>
<h2 id="json-dom">JSON DOM measurements</h2>
<p>For a comparison with yyjson and simdjson, see the <a href="https://github.com/CLI20-dev/hosq/blob/dev/bench/json_dom/README.md">full-document results and methodology</a>. The archived comparison uses yyjson 0.5.1 and simdjson 5.0.2. The runner also supports separate fresh and reused parser runs.</p>
<p>In a separate <a href="https://github.com/CLI20-dev/hosq/pull/49">Apple M3 Max experiment</a>, both HOSQ variants parsed the same 286-byte <code>service-config</code> document with a fixed reader and borrowed input. Times are nanoseconds per document. Lower is faster.</p>
<div class="table-scroll" tabindex="0" role="region" aria-label="JSON DOM construction time"><table>
<thead><tr><th scope="col">Storage</th><th scope="col">Fresh</th><th scope="col">Reused</th></tr></thead>
<tbody>
<tr><th scope="row"><a href="../dom.html#static-dom"><code>StaticDom&lt;64&gt;</code></a></th><td>117.83 ns</td><td>115.35 ns</td></tr>
<tr><th scope="row"><a href="../dom.html#reuse"><code>Dom</code></a></th><td>142.87 ns</td><td>117.81 ns</td></tr>
</tbody></table></div>
<p>Reuse calls <code>reset()</code> before parsing. The dynamic reuse case reserves 64 nodes before timing. Each figure is the median of 12 process medians. Results depend on the input. The dynamic DOM was faster on the larger GeoNames control.</p>
<h2 id="formats">Seven-format comparison</h2>
<p class="conditions">{conditions}</p>
<h2 id="cases">Document schemas</h2>
<p>These five synthetic workloads vary the document shape, field names, value types and size. Compare implementations within a row of one workload. Each result page includes its schema, a fixture excerpt and the timed operations.</p>
<ul class="bench-cases">{"".join(entries[c] for c in SCHEMAS)}</ul>
<h2 id="real-json">Large JSON documents</h2>
<p>These two JSON workloads use public geographic data. See the <a href="{REPO}/blob/dev/bench/README.md#large-json-documents">sources, licenses and transformations</a>.</p>
<ul class="bench-cases">{"".join(entries[c] for c in REAL_JSON)}</ul>
<h2 id="types">Controlled record profiles</h2>
<p>These seven microbenchmarks hold the schema fixed at 512 records and vary the values. Use them to isolate the cost of long strings, escaping or numeric arrays.</p>
<ul class="bench-cases">{"".join(entries[c] for c in PROFILES)}</ul>
<h2 id="method">Measurement method</h2>
<p>Each seed shuffles object keys in the seven document workloads and record fields in the seven controlled profiles while preserving values and array order. Readers for a given format share the same input bytes. Typed writers emit schema order. Correctness checks run outside timing.</p>
<p>These are steady-state, in-memory CPU times for one document. Each iteration uses a fresh result or output buffer. File I/O, fixture generation and subsequent application queries are outside the timed loop. Google Benchmark interleaves repetitions. The comparison is specific to these inputs and adapters.</p>
<p>For each distinct wire input we take the median CPU time across repetitions, then the median across those inputs. Each result page also shows the distribution of per-input medians. Glaze 9.1.0 supports typed BSON. Generic BSON and both FlexBuffers adapters are unavailable in that version. The JSON comparison includes nlohmann/json and yyjson 0.12.0.</p>
<p>HOSQ reads into a fresh <code>Document&lt;T&gt;</code> including the input copy. The DOM uses 16-byte nodes for containers, keys and scalar values. String bytes and spare capacity are additional. The JSON reader runs without JIT in this build. It preserves repeated members in order by default. Use <a href="../dom.html#node-capacity"><code>check_duplication</code></a> to reject duplicate keys. The CBOR and MessagePack DOM readers reject duplicate keys.</p>
<p>With flags set to zero, <a href="https://github.com/ibireme/yyjson/blob/0.12.0/src/yyjson.c">yyjson 0.12.0</a> keeps the padded input copy and value array in separate allocations. Strings refer to the input copy. The typed adapters in this run built owning C++ strings and containers.</p>
<h2 id="reproduce">Reproduce the run</h2>
<figure class="listing"><figcaption><span>All formats and input profiles</span><span class="language">Shell</span></figcaption>
<pre tabindex="0"><code class="language-sh"><span class="fn">nix</span> run .#bench-report -- ./build/bench-report \\
  <span class="flag">--seeds</span> <span class="num">{seeds}</span> <span class="flag">--repetitions</span> <span class="num">{reps}</span> <span class="flag">--min-time</span>=<span class="num">{min_time}</span></code></pre></figure>
<p><a href="data/samples.csv.gz" download>Download all individual measurements (CSV.gz)</a>, including the seed, wire fingerprint, iteration count and CPU time for each repetition. See the <a href="{REPO}/tree/dev/bench">benchmark suite</a> for fixtures and implementations.</p>
<h2 id="other">Other benchmarks</h2>
<ul><li><a href="{REPO}/tree/dev/bench/comparison">JSON-specific workloads</a>, including field selection, pretty input and DOM access.</li>
<li><a href="{REPO}/tree/dev/bench/compile_time">Compile-time measurements</a> for schema decoding.</li>
<li><a href="{REPO}/tree/dev/bench/performance">PR performance checks</a> for revision comparisons.</li>
<li>Earlier results from <a href="{REPO}/blob/dev/docs/benchmarks/format-comparison-2026-12-07.md">the seven-format comparison</a> (<a href="format-comparison-2026-12-07.csv">CSV</a>) and <a href="{REPO}/blob/dev/docs/benchmarks/fast-reader-2026-11-30.md">the JSON reader study</a>.</li></ul>'''
    return page("Format benchmarks", body, [("json-dom", "JSON DOM measurements"), ("formats", "Seven-format comparison"),
                ("cases", "Document schemas"), ("real-json", "Large JSON documents"), ("types", "Controlled profiles"),
                ("method", "Measurement method"), ("reproduce", "Reproduce the run"), ("other", "Other benchmarks")])


def chart(values, labels):
    # Map all series onto one log axis, leaving headroom for markers at each end.
    logs = [math.log10(x) for x in values.values()]
    lo, hi = min(logs) - .075, max(logs) + .075

    def position(value):
        return f"{100 * (math.log10(value) - lo) / (hi - lo):.3f}%"

    ticks = [m * 10**p for p in range(math.floor(lo), math.ceil(hi) + 1) for m in (1, 2, 5)
             if min(values.values()) <= m * 10**p <= max(values.values())]
    if len(ticks) > 6:
        ticks = ticks[::2]
    grid = "".join(f'<i class="gridline" style="left:{position(t)}"></i>' for t in ticks)
    axis = "".join(f'<span style="left:{position(t)}">{t:,g}</span>' for t in ticks)
    legend = "".join(f'<span><i class="dot {lib}"></i>{name}</span>' for lib, name in NAMES.items() if lib in labels)
    groups = []
    for fmt, name in FORMATS.items():
        if not any(key == fmt for key, _ in values):
            continue
        markers = []
        precision = time_precision(values, fmt)
        for idx, label in enumerate(labels):
            lib = REFERENCES[fmt] if label == "reference" else label
            if (fmt, lib) in values:
                value = values[fmt, lib]
                hint = f"{name} · {library_name(lib) if label == 'reference' else NAMES[label]} · {value:,.{precision}f} µs"
                markers.append(f'<i title="{hint}" class="dot {label}" '
                               f'style="left:{position(value)};top:{10 + idx * 80 / (len(labels) - 1)}%"></i>')
        groups.append(f'<div class="format-name"><strong>{name}</strong>'
                      f'<small><i class="dot reference"></i>{library_name(REFERENCES[fmt])}</small></div>'
                      f'<div class="plot-track">{grid}{"".join(markers)}</div>')
    return (f'<div class="plot-legend">{legend}</div><div class="dotplot" aria-hidden="true">'
            f'{"".join(groups)}<div></div><div class="plot-axis">{axis}</div></div>')


def highlight_json(doc):
    text = json.dumps(doc, indent=2, ensure_ascii=False)
    tokens = re.compile(r'("(?:\\.|[^"\\])*")(?=\s*:)|("(?:\\.|[^"\\])*")|(-?\d+(?:\.\d+)?(?:[Ee][+-]?\d+)?)|(true|false|null)')
    out = []
    start = 0
    for match in tokens.finditer(text):
        token = ("key", "str", "num", "kw")[match.lastindex - 1]
        out.extend((escape(text[start:match.start()]), f'<span class="{token}">{escape(match.group(), quote=False)}</span>'))
        start = match.end()
    return "".join(out) + escape(text[start:])


def example(case):
    path = INPUTS / "json" / case / "input.json"
    doc = json.loads(path.read_text())
    notes = []
    if case == "natural-earth":
        doc["features"] = [min(doc["features"], key=lambda feature: len(json.dumps(feature)))]
        notes.append("The example shows one complete polygon. The bounding box at the root covers the original collection.")
    elif case == "geonames":
        doc["cities"] = doc["cities"][:2]
        notes.append("The example shows the first two cities.")
    elif case == "station-window":
        for key in ("celsius", "pressure_pa", "quality_flags"):
            doc[key] = doc[key][:4]
        notes.append("The example shows four of 2,048 entries in each column.")
    elif case == "order-ledger":
        doc["orders"] = doc["orders"][1:2]
        notes.append("The example shows the second of 128 orders, including its complete line item.")
    elif case == "translation-map":
        doc["messages"] = dict(list(doc["messages"].items())[:4])
        notes.append("The example shows four of the 64 dictionary entries.")
    elif case == "route-network":
        doc["routes"] = doc["routes"][:1]
        stops = doc["routes"][0]["stops"]
        doc["stops"] = [stop for stop in doc["stops"] if stop["code"] in stops]
        notes.append("The example shows one route and the three stops it references.")
    elif case in PROFILES:
        records = doc["records"]
        index = 1 if case == "sparse-short" else 0
        record = records[index]
        doc["records"] = [record]
        notes.append(f"The example shows record {index + 1} of {len(records)}.")
        if case == "long-unicode":
            text = record["name"]
            record["name"] = re.split(r"(?<=[.。।؟])\s*", text, maxsplit=1)[0]
            notes.append(f"Only the first sentence of the {len(text.encode()):,}-byte name is shown.")
        elif len(record["name"]) > 128:
            name = record["name"]
            record["name"] = name[:40]
            notes.append(f"The name is shortened to the first 40 characters of {len(name.encode()):,} bytes.")
        if len(record["scores"]) > 8:
            scores = record["scores"]
            record["scores"] = scores[:8]
            notes.append(f"The scores array shows the first 8 of {len(scores)} integers.")
    else:
        notes.append("The example contains the complete configuration.")
    if case in REAL_JSON:
        source = f'<a href="{REPO}/blob/dev/bench/read/json/{case}/input.json">Full JSON fixture</a>'
    else:
        generator = "workloads/fixtures.py" if case in SCHEMAS else f"cases/{case}.hh"
        source = (f'<a href="{REPO}/blob/dev/bench/{generator}">Input definition</a> · '
                  f'<a href="{REPO}/blob/dev/bench/README.md#benchmark-inputs">Generate all formats</a> · '
                  f'<a href="{REPO}/blob/dev/bench/inputs.sha256">SHA-256</a>')
    return f'''<h2 id="example">Document example</h2>
<p>{"This workload runs only on JSON." if case in REAL_JSON else "The JSON fixture shows the document shape shared by all seven formats."} {" ".join(notes)}</p>
<figure class="listing"><figcaption><span>{case}</span><span class="language">JSON</span></figcaption>
<pre tabindex="0"><code class="language-json">{highlight_json(doc)}</code></pre></figure>
<p>{source}</p>'''


def result(case, op, rows, conditions, sizes):
    values = {(r["format"], r["library"]): float(r["median_cpu_us"]) for r in rows
              if r["median_cpu_us"] != "N/A"}
    heading = op.title()
    schema = case in SCHEMAS or case in REAL_JSON
    models = dict(READ_TYPES if op == "read" or schema else WRITE_TYPES)
    if schema:
        plain = "".join(part.title() for part in case.split("-"))
        models.update(hosq=plain + "Fields", glaze=plain)
        models["yyjson-typed"] = plain
    source_dir = "workloads" if schema else "cases"
    case_notes = ""
    if case == "translation-map":
        case_notes = "<p>Each dictionary key is a string. HOSQ stores key/value pairs in <code>hosq::MappingValue</code>, and the Glaze model uses <code>std::map&lt;std::string, std::string&gt;</code>. Read time includes constructing those containers.</p>"
    elif case == "station-window":
        case_notes = "<p>The typed models own two integer vectors and one double vector. For CBOR, the Glaze writer exposes the same vector-backed data through a range that emits ordinary CBOR arrays.</p>"
    if case in REAL_JSON and op == "read":
        case_notes = (f'<p><strong>yyjson + C++</strong> includes parsing, copying all fields into the same '
                      f'owning C++ model as Glaze typed and freeing both results. The yyjson column measures '
                      f'only the immutable DOM, including its release. <a href="{REPO}/blob/dev/bench/workloads/yyjson_typed.hh">Extraction code</a></p>')
    headers = []
    labels = labels_for(case, f"{op}-fresh")
    for label in labels:
        name = NAMES[label]
        model = models.get(label)
        if op == "write" and (not schema or case == "station-window") and label == "glaze":
            name += "<small>type by format</small>"
        elif model:
            name += f"<small><code>{model}</code></small>"
        headers.append(f'<th scope="col">{name}</th>')
    peer = "write" if op == "read" else "read"
    table = []
    for fmt, name in formats_for(case).items():
        fastest = min(value for (key, _), value in values.items() if key == fmt)
        precision = time_precision(values, fmt)
        cells = []
        for label in labels:
            lib = REFERENCES[fmt] if label == "reference" else label
            value = values.get((fmt, lib))
            if value is None:
                cells.append('<td aria-label="Unavailable">—</td>')
                continue
            timing = f"{value:,.{precision}f}"
            if timing == f"{fastest:,.{precision}f}":
                timing = f'<strong class="fastest">{timing}</strong>'
            library = f'<small>{library_name(lib)}</small>' if label == "reference" else ""
            if (op == "read" or schema) and label == "reference":
                library += f'<small><code>{REFERENCE_READ_TYPES[fmt]}</code></small>'
            elif op == "write" and (not schema or case == "station-window") and label == "glaze":
                model = models["glaze"]
                if fmt == "cbor":
                    model = "StationColumns&lt;OrdinaryCborArray&gt;" if schema else "OrdinaryCborDoc"
                library = f'<small><code>{model}</code></small>'
            cells.append(f'<td>{timing}{library}</td>')
        table.append(f'<tr><th scope="row">{name}<small>{sizes[fmt, case]:,} B</small></th>{"".join(cells)}</tr>')
    note = ("Reads include creating and destroying the result. libbson and FlatBuffers validate the bytes and return a borrowed view. The other format-specific readers build a document tree."
            if op == "read" else
            "Writes include allocating a fresh output buffer. HOSQ DOM, Glaze generic and yyjson serialize a prepared document. The other format-specific writers start from prepared C++ records, including any tree or builder construction in the timed operation.")
    if schema and op == "write":
        note = ("The typed writers start from populated C++ models. The DOM writers serialize a prepared native document. "
                "libbson and FlatBuffers traverse a verified view to rebuild a fresh output. Each timing includes output allocation and release.")
    if case in REAL_JSON:
        note = ("Reads include building and releasing a fresh typed model or DOM." if op == "read" else
                "Writes serialize a prepared typed model or DOM and include output allocation and release.")
    routes = " ".join(f'<a href="{c}-{op}.html">{c}</a>' for c in CASES if c != case)
    basename = f"{case}-{op}"
    body = f'''<nav class="case-links" aria-label="Benchmark navigation"><a href="index.html#cases">All profiles</a><a href="{case}-{peer}.html">{peer.title()} this profile</a></nav>
<h1>{heading} · {case}</h1>
<p class="lead">{CASES[case]}</p><p class="conditions">{conditions}</p>
{example(case)}
{case_notes}
<h2 id="comparison">{heading} time by format</h2>
<figure class="chart"><figcaption>Median CPU time in µs per document · log scale · faster to the left</figcaption>
{chart(values, labels)}</figure>
<h2 id="measurements">Measurements</h2><p>{note} The size under each format is the input byte count for seed 0.</p>
<div class="table-scroll" role="region" tabindex="0" aria-label="{heading} times in microseconds per document"><table class="bench-matrix">
<caption>Median {op} time (µs per document) · {"result types" if op == "read" else "input types"}</caption>
<thead><tr><th scope="col">Format<small>Input size</small></th>{"".join(headers)}</tr></thead>
<tbody>{"".join(table)}</tbody></table></div>
<p><a href="data/{basename}.csv" download>Download {op} times (CSV)</a> · <a href="{REPO}/blob/dev/bench/{source_dir}/{case}.hh">Input profile source</a></p>
{yyjson_timing(op, schema)}
<h2 id="distribution">Variation across inputs</h2>
<details><summary>Show the {op} histogram</summary>
<figure class="distribution"><img loading="lazy" src="plots/{basename}.png" width="1260" height="{420 if case in REAL_JSON else 1400}" alt="Histograms by format. The horizontal axis gives CPU time and the vertical axis counts distinct inputs at each time."></figure></details>
<h2 id="profiles">More {op} benchmarks</h2>
<nav class="case-links" aria-label="Other {op} profiles">{routes}</nav>'''
    return page(f"{heading} · {case}", body, [("example", "Document example"), ("comparison", f"{heading} time by format"),
                ("measurements", "Measurements"), ("distribution", "Variation across inputs"),
                ("profiles", "More profiles")], case, op)


def yyjson_timing(op, schema):
    if op == "write":
        return ('<p>yyjson starts with a prepared immutable <code>yyjson_doc</code>. Each timed iteration '
                'serializes it with <code>yyjson_write</code> and frees the output buffer.</p>')
    return f'''<h3>What the yyjson read measures</h3>
<p>Each iteration calls <code>yyjson_read</code> with flags set to zero and frees the resulting <code>yyjson_doc</code>.
The parser copies the input, decodes strings and numbers, and builds an immutable DOM in a contiguous array of 16-byte values.
The <strong>yyjson</strong> column ends at the DOM. Where shown, <strong>yyjson + C++</strong> also extracts the fields into owning records. The benchmark verifies the result before timing.
HOSQ typed and Glaze typed populate C++ record fields during parsing. HOSQ DOM builds a mutable <code>hosq::Dom</code>.</p>
<p><a href="{REPO}/blob/dev/bench/{"workloads/run.hh" if schema else "read/benchmark.hh"}">Read loop</a> · <a href="https://github.com/ibireme/yyjson/blob/0.12.0/src/yyjson.h#L4753-L4781">yyjson value layout</a> · <a href="{REPO}/blob/dev/bench/comparison/dom.cc">Separate DOM lookup benchmarks</a></p>'''


def publish_samples(raw, seeds):
    with (
        (SITE / "data/samples.csv.gz").open("wb") as output,
        gzip.GzipFile(fileobj=output, mode="wb", mtime=0) as compressed,
        io.TextIOWrapper(compressed, encoding="utf-8", newline="") as stream,
    ):
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(("format", "case", "operation", "library", "seed", "wire_fingerprint", "input_bytes", "repetition", "iterations", "cpu_us"))
        for fmt in FORMATS:
            for seed in range(seeds):
                run = json.loads((raw / f"{fmt}-{seed}.json").read_text())
                for row in run["benchmarks"]:
                    if row["run_type"] != "iteration":
                        continue
                    case, op, library = row["run_name"].split("/")
                    writer.writerow((fmt, case, op, library, seed, run["context"][f"wire-{case}"],
                                     run["context"][f"bytes-{case}"], row["repetition_index"],
                                     row["iterations"], row["cpu_time"] * UNITS[row["time_unit"]]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("report", type=Path)
    parser.add_argument("--platform", required=True)
    parser.add_argument("--min-time", required=True)
    args = parser.parse_args()
    with (args.report / "summary.csv").open() as stream:
        reader = csv.DictReader(stream)
        rows = list(reader)
        fields = reader.fieldnames
    expected = {(fmt, case, f"{op}-fresh", REFERENCES[fmt] if lib == "reference" else lib)
                for case in CASES for fmt in formats_for(case) for op in ("read", "write")
                for lib in labels_for(case, f"{op}-fresh") if not lib.startswith("yyjson") or supported(fmt, lib)}
    keys = {(r["format"], r["case"], r["operation"], r["library"]) for r in rows}
    if keys != expected or len(keys) != len(rows) or set(CASES) != {p.parent.name for p in (INPUTS / "json").glob("*/input.json")}:
        raise ValueError("Case or implementation coverage differs from the benchmark suite")
    for r in rows:
        fmt, lib = r["format"], r["library"]
        label = "reference" if lib == REFERENCES[fmt] else lib
        if supported(fmt, label) != (r["median_cpu_us"] != "N/A"):
            raise ValueError(f"Unexpected availability for {fmt}/{lib}")
    raw = args.report / "raw"
    sizes = {}
    for fmt in FORMATS:
        context = json.loads((raw / f"{fmt}-0.json").read_text())["context"]
        for case in CASES:
            if fmt in formats_for(case):
                sizes[fmt, case] = int(context[f"bytes-{case}"])
    first = json.loads((raw / "json-0.json").read_text())
    date = first["context"]["date"][:10]
    reps = first["benchmarks"][0]["repetitions"]
    seeds = len(list(raw.glob("json-*.json")))
    conditions = f"{escape(args.platform)} · {seeds} seeds × {reps} repetitions · {date}"
    (SITE / "plots").mkdir(exist_ok=True)
    (SITE / "data").mkdir(exist_ok=True)
    publish_samples(raw, seeds)
    for case in CASES:
        for op in ("read", "write"):
            part = [r for r in rows if r["case"] == case and r["operation"] == f"{op}-fresh"]
            name = f"{case}-{op}"
            shutil.copyfile(args.report / f"{name}-fresh.png", SITE / "plots" / f"{name}.png")
            with (SITE / "data" / f"{name}.csv").open("w", newline="") as stream:
                writer = csv.DictWriter(stream, fieldnames=fields, lineterminator="\n")
                writer.writeheader()
                writer.writerows(part)
            (SITE / f"{name}.html").write_text(result(case, op, part, conditions, sizes))
    (SITE / "index.html").write_text(catalog(conditions, seeds, reps, escape(args.min_time)))


if __name__ == "__main__":
    main()
