"""Publish a bench/report.py run as static, per-operation benchmark pages."""

import argparse
import csv
import gzip
import hashlib
import io
import json
import math
import os
import re
import shutil
from statistics import geometric_mean, median
from html import escape
from pathlib import Path

from json_dom.irregular_tree import tree
from report import (DOM_PEERS, DOM_TRUSTED, JSON_DOCUMENTS, REFERENCES, UNITS,
                    include_column, labels_for, supported)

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
    "escaped-text": "Each string contains a JSON file manifest with indented lines and Windows paths.",
    "long-ascii": "512 distinct 4 KiB access logs use brackets and spaces to avoid JSON escapes.",
    "long-escaped": "The same 4 KiB logs use quoted requests and line breaks in Apache Common Log Format.",
    "long-unicode": "Each record contains about 4 KiB of multilingual library notices, assembled from complete passages.",
}
GEOGRAPHIC = {
    "natural-earth": "Natural Earth land polygons with 60,636 coordinate pairs in 1,419 features.",
    "geonames": "GeoNames records for 12,415 cities with local and ASCII names, coordinates and population.",
}
CASES = {**SCHEMAS, **GEOGRAPHIC, **PROFILES}
FORMATS = {"json": "JSON", "toml": "TOML", "yaml": "YAML", "msgpack": "MessagePack",
           "cbor": "CBOR", "bson": "BSON", "flexbuffers": "FlexBuffers"}
NAMES = {"hosq": "HOSQ typed", "hosq-dom": "HOSQ DOM", "glaze": "Glaze typed",
         "glaze-generic": "Glaze generic", "reference": "Per-format library", "yyjson": "yyjson",
         "yyjson-typed": "yyjson + C++", "hosq-trusted": "HOSQ typed · UTF-8 off",
         "hosq-dom-trusted": "HOSQ DOM · UTF-8 off",
         "hosq-write-trusted": "HOSQ typed · UTF-8 off",
         "hosq-dom-write-trusted": "HOSQ DOM · UTF-8 off",
         "libbson-utf8": "libbson + UTF-8"}
CONTROLS = {"hosq-trusted", "hosq-dom-trusted", "libbson-utf8",
            "hosq-write-trusted", "hosq-dom-write-trusted"}
READ_TYPES = {"hosq": "HosqDocument", "hosq-dom": "hosq::Dom", "glaze": "GlazeDocument",
              "glaze-generic": "glz::generic_u64", "yyjson": "yyjson_doc"}
WRITE_TYPES = {**READ_TYPES, "hosq": "HosqDoc", "glaze": "PlainDoc", "reference": "PlainDoc"}
REFERENCE_READ_TYPES = {"json": "nlohmann::json", "toml": "toml::table", "yaml": "ryml::Tree",
                        "msgpack": "msgpack::object_handle", "cbor": "CborDocument",
                        "bson": "BsonView", "flexbuffers": "flexbuffers::Reference"}


def reference_links(case):
    return " · ".join(
        f'<a href="{REPO}/blob/dev/bench/reference/{case}-{style}.json" '
        f'data-reference="{case}-{style}.json" aria-label="{case} {style} JSON">{style.title()}</a>'
        for style in ("pretty", "compact")
    )


def library_name(library):
    return {"nlohmann-json": "nlohmann/json", "flatbuffers": "FlatBuffers"}.get(library, library)


def time_precision(values, fmt):
    fastest = min(value for (key, _), value in values.items() if key == fmt)
    if fastest < 1:
        return 3
    return 2 if fastest < 10 else 1


def page(title, body, outline, *, detail=False):
    links = "\n".join(f'<li><a href="#{anchor}">{label}</a></li>' for anchor, label in outline)
    return f'''<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>{title} · HOSQ benchmarks</title>
  <link rel="stylesheet" href="../stylesheets/hosq.css">
  <link rel="stylesheet" href="../stylesheets/benchmarks.css">
</head>
<body class="{'benchmark-detail' if detail else 'benchmark-index'}">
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
          <li><a href="index.html" aria-current="{'location' if detail else 'page'}">Benchmarks</a></li></ul>
    </nav>
    <main id="content">
{body}
    </main>
    <aside class="outline"><nav aria-label="On this page"><p class="nav-label">On this page</p>
      <ul>{links}</ul>
    </nav></aside>
  </div>
  <script src="platform.js"></script>
</body>
</html>
'''


def comparison(fmt, op, pair):
    """Select by policy before looking at any time. Shared by both tables."""
    subject = "hosq" if pair == "typed" else "hosq-dom"
    library = "yyjson" if fmt == "json" else REFERENCES[fmt]
    peer = {"native": library, "typed": "glaze", "generic": "glaze-generic", "internal": "hosq"}[pair]
    policy = ""
    if pair == "native" and op == "read":
        peer = DOM_PEERS[fmt]
        if fmt in DOM_TRUSTED:
            subject = "hosq-dom-trusted"
        policy = "Trusted UTF-8" if fmt in DOM_TRUSTED else "Both on"
    elif pair == "native":
        # Neither partial checking nor rewriting malformed bytes has a
        # matching HOSQ switch. Keep those controls explicitly separate.
        if fmt in ("json", "toml"):
            policy = "UTF-8 differs"
        else:
            subject = "hosq-dom-write-trusted"
            policy = "Trusted UTF-8"
    elif pair in ("typed", "generic") and supported(fmt, peer):
        if op == "write":
            subject += "-write-trusted"
            policy = "Trusted UTF-8"
        elif fmt == "json":
            policy = "Both on"
        else:
            subject += "-trusted"
            policy = "Trusted UTF-8"
    return dict(source=subject, peer=peer, policy=policy)


def overview(times, peers):
    rows = []
    for fmt, name in FORMATS.items():
        reference = "yyjson" if fmt == "json" else REFERENCES[fmt]
        groups = [([*SCHEMAS, *GEOGRAPHIC], f"{name} · P0"), (list(CASES), name)]
        for inputs, label in groups:
            cells = []
            for pair in ("typed", "generic", "native"):
                for op in ("read", "write"):
                    values = [times[f"{case}/{op}/{fmt}"] for case in inputs]
                    pair_info = comparison(fmt, op, pair)
                    source, peer = pair_info["source"], pair_info["peer"]
                    if peers and (fmt, pair, op) == ("json", "native", "read"):
                        values = [peers[c] for c in inputs]
                        source = "hosq"
                    if peer not in values[0]:
                        cells.append("<td>—</td>")
                        continue
                    ratio = geometric_mean(row[peer] / row[source] for row in values)
                    cells.append(f"<td>{ratio:.2f}×</td>")
            view = " *" if fmt in ("bson", "flexbuffers") else ""
            rows.append(f'<tr><th scope="row">{label}<small>{len(inputs)} cases</small></th>'
                        f'{"".join(cells)}<td>{library_name(reference)}{view}</td></tr>')
            if peers and fmt == "json":
                ratio = geometric_mean(peers[c]["simdjson"] / peers[c]["hosq"] for c in inputs)
                rows.append(f'<tr><th scope="row">{label}<small>{len(inputs)} cases</small></th>'
                            f'<td colspan="4">—</td><td>{ratio:.2f}×</td><td>—</td>'
                            '<td><a href="#json-peers">simdjson</a></td></tr>')
    return "".join(rows)


def json_input_study(raw, seeds, reps, site):
    """Compare both layouts in a separate series, without double-counting P0."""
    samples = {}
    inputs = {}
    originals = {}
    records = []
    for seed in range(seeds):
        suite = json.loads((raw / f"json-{seed}.json").read_text())["context"]
        for mode in ("original", "seeded"):
            run = json.loads((raw / "json-inputs" / f"{mode}-{seed}.json").read_text())
            ctx = run["context"]
            for case in JSON_DOCUMENTS:
                wire = ctx[f"wire-{case}"]
                size = int(ctx[f"bytes-{case}"])
                if mode == "seeded" and wire != suite[f"wire-{case}"]:
                    raise ValueError(f"Input differs from matrix for {case}, seed {seed}")
                key = case, mode
                if inputs.setdefault(key, size) != size:
                    raise ValueError(f"Inconsistent input size for {case}, {mode}")
                if mode == "original" and originals.setdefault(case, wire) != wire:
                    raise ValueError(f"Original input changed for {case}")
            for r in run["benchmarks"]:
                if r["run_type"] != "iteration":
                    continue
                case, op, lib = r["run_name"].split("/")
                if op != "read-fresh" or r.get("error_occurred"):
                    raise ValueError(r["name"])
                us = r["cpu_time"] * UNITS[r["time_unit"]]
                samples.setdefault((case, mode, lib, seed), []).append(us)
                records.append((case, mode, seed, lib, ctx[f"wire-{case}"], inputs[case, mode],
                                r["repetition_index"], r["iterations"], us))
    ratios = {"original": [], "seeded": []}
    rows = []
    for case in JSON_DOCUMENTS:
        cells = []
        for mode in ("original", "seeded"):
            times = []
            for lib in ("hosq-dom", "yyjson"):
                runs = [samples[case, mode, lib, i] for i in range(seeds)]
                if any(len(run) != reps for run in runs):
                    raise ValueError(f"Missing repetitions for {case}, {mode}, {lib}")
                times.append(median(map(median, runs)))
            h, y = times
            ratio = y / h
            ratios[mode].append(ratio)
            cls = "gain" if ratio > 1.01 else "loss" if ratio < .99 else "even"
            cells.append(f'<td>{inputs[case, mode]:,}</td><td>{h:,.4g}</td><td>{y:,.4g}</td>'
                         f'<td class="{cls}">{ratio:.2f}×</td>')
        rows.append(f'<tr><th scope="row">{case}</th>{"".join(cells)}</tr>')
    with (site / "data/json-inputs.csv").open("w", newline="") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(("case", "input", "round", "library", "wire_fingerprint", "input_bytes",
                         "repetition", "iterations", "cpu_us"))
        writer.writerows(records)
    columns = '<th scope="col">Bytes</th><th scope="col">HOSQ</th><th scope="col">yyjson</th><th scope="col">Ratio</th>'
    totals = "".join(f'<td colspan="4">{geometric_mean(values):.2f}× · '
                     f'{sum(v > 1 for v in values)} / {len(values)} faster</td>'
                     for values in ratios.values())
    return f'''<details class="study" id="json-inputs"><summary>JSON DOM reads by input layout</summary>
<p>The original keeps the file's key order and spacing. The seeded version shuffles keys within objects and emits compact JSON. Values and array order stay the same. The two geographic files are already compact.</p>
<p>Fresh DOM · µs per document · above 1× favors HOSQ</p>
<div class="table-scroll" tabindex="0" role="region" aria-label="Original and shuffled JSON DOM times">
<table class="input-study"><thead><tr><th rowspan="2" scope="col">Document</th>
<th colspan="4" scope="colgroup">Original file</th><th colspan="4" scope="colgroup">Compact, shuffled keys</th></tr>
<tr>{columns}{columns}</tr></thead><tbody>{"".join(rows)}</tbody>
<tfoot><tr><th scope="row">P0 geo. mean</th>{totals}</tr></tfoot></table></div>
<p class="matrix-note">CPU µs per document, including the input copy and destruction of each fresh DOM. Ratios divide yyjson time by HOSQ time. Above 1× favors HOSQ. Both readers use the same bytes in each comparison. HOSQ runs with JIT off.</p>
<p class="matrix-note">This separate run alternates which layout goes first across {seeds} rounds. Each time is the median of round medians ({reps} repetitions per round). The round number selects the shuffle seed. These results do not enter the format averages. <a href="data/json-inputs.csv" download>Download paired samples ↓</a></p></details>'''


def json_lifecycle_study():
    """Keep the dated, wall-clock experiment separate from suite CPU times."""
    source = "data/json-lifecycle-2026-12-14.csv.gz"
    with gzip.open(SITE / source, "rt") as stream:
        samples = [r for r in csv.DictReader(stream) if r["input"] == "shuffle"]
    readers = ("hosq-5ea9dff", "hosq-3e8cfe4", "yyjson", "simdjson")
    modes = (("fresh", "Fresh"), ("reuse", "Reuse + copy"), ("prepared", "Prepared"))
    rows = []
    for case in ("service-config", "order-ledger", "route-network"):
        for mode, label in modes:
            cells = []
            for reader in readers:
                values = [float(r["elapsed_us"]) for r in samples
                          if (r["case"], r["mode"], r["library"]) == (case, mode, reader)]
                if len(values) != 7 * (11 + 12):
                    raise ValueError(f"Incomplete lifecycle data for {case}/{mode}/{reader}")
                cells.append(f"<td>{median(values):.4g}</td>")
            rows.append(f'<tr><th scope="row">{case}</th><td>{label}</td>{"".join(cells)}</tr>')
    return f'''<h2 id="lifecycle">JSON DOM reads with and without storage reuse</h2>
<p>Which costs belong in the timer? For a one-off read, start with Fresh. For repeated requests, use Reuse + copy. Prepared measures parsing when the bytes are already in place.</p>
<p>Compact JSON with shuffled keys · median elapsed µs per document · lower is faster</p>
<div class="table-scroll" tabindex="0" role="region" aria-label="JSON DOM lifecycle times">
<table><thead><tr><th scope="col">Document</th><th scope="col">Setup</th>
<th scope="col">HOSQ before</th><th scope="col">HOSQ after</th><th scope="col">yyjson</th><th scope="col">simdjson</th></tr></thead>
<tbody>{"".join(rows)}</tbody></table></div>
<ul>
<li><strong>Fresh</strong> includes construction, copying, parsing and destruction. HOSQ adds 64 zero bytes, yyjson uses default flags and simdjson creates a parser per document.</li>
<li><strong>Reuse + copy</strong> includes HOSQ <code>reset</code>, <code>assign</code> and <code>parse</code>. yyjson copies into a reusable pool and frees the document. simdjson reuses its parser and copies the input.</li>
<li><strong>Prepared</strong> starts with an assigned HOSQ document, padded in-place input and a pool for yyjson, or a padded string and reusable parser for simdjson. Each implementation cycles through prewarmed slots. Input preparation and destruction are outside timing.</li>
</ul>
<p>The <a href="{REPO}/compare/5ea9dff...3e8cfe4">change between the two HOSQ versions</a> affects nested objects with reordered keys. It looks ahead for possible separators and checks them against the decoded values. It also handles short integers directly. Only <code>order-ledger</code> exercises this path among these three workloads.</p>
<p class="matrix-note">Separate experiment on 2026-12-14 · Apple M3 Max · Nix Clang 21.1.8 · C++23 -O3 · JSON JIT off · yyjson 0.12.0 · simdjson DOM 5.0.2. We checked decoded output and key order outside timing, then randomized reader order across seven seeds and two link orders (11 + 12 rounds per seed). The 161 measurements per cell exclude later traversal. Ownership and cache conditions vary across setups, so subtracting rows does not isolate copy time. <a href="{source}" download>Download elapsed times ↓</a></p>'''


def dom_utf8_study(times):
    """Keep fresh DOM construction in both HOSQ series."""
    def row(fmt, case, title):
        values = times[f"{case}/read/{fmt}"]
        on, off, ref = (values[k] for k in ("hosq-dom", "hosq-dom-trusted", REFERENCES[fmt]))
        cells = "".join(f"<td>{t:.{4 if t < 1 else 2}f}</td>" for t in (on, off, ref))
        return (f'<tr><th scope="row">{title}</th>{cells}'
                f'<td>{ref / on:.2f}×</td><td>{ref / off:.2f}×</td></tr>')

    def table(label, rows):
        return f'''<div class="table-scroll" tabindex="0" role="region" aria-label="{label} DOM reads">
<table class="utf8-times"><thead><tr><th scope="col">{label}</th><th scope="col">HOSQ on</th>
<th scope="col">HOSQ off</th><th scope="col">Library</th><th scope="col">Library / on</th>
<th scope="col">Library / off</th></tr></thead><tbody>{"".join(rows)}</tbody></table></div>'''

    formats = [f for f in FORMATS if f in DOM_TRUSTED]
    preview = table("long-unicode", [row(f, "long-unicode", FORMATS[f]) for f in formats])
    details = []
    for fmt in formats:
        rows = [row(fmt, case, case) for case in CASES]
        details.append(f'<details class="utf8-format"><summary>{FORMATS[fmt]} · {REFERENCES[fmt]} · all workloads</summary>'
                       f'{table("Workload", rows)}</details>')
    bson = times["long-unicode/read/bson"]
    return f'''<details class="study" id="dom-utf8"><summary>UTF-8 validation in DOM reads</summary>
<p>The main table matches text checks by library. JSON and TOML (toml++) check both keys and values. The four columns below assume valid UTF-8. HOSQ still copies input, builds a fresh DOM and releases it. The table uses the off column for those comparisons. Times are median CPU µs per document. Above 1× favors HOSQ.</p>
{preview}
<p>MessagePack uses msgpack-cxx to unpack a tree. FlexBuffers uses FlatBuffers to verify the buffer and return a borrowed root. Turning off text validation still leaves HOSQ with the cost of owning the buffer and building nodes.</p>
{"".join(details)}
<p><strong>BSON *</strong> · libbson 1.30.3 rejected malformed keys but accepted malformed nested values. The matched adapter adds a timed walk with <code>bson_utf8_validate</code> over string values after structural validation. This costs an extra traversal. For <code>long-unicode</code> the standard borrowed view takes {bson["libbson"]:.2f} µs, the checked view {bson["libbson-utf8"]:.2f} µs and the owned HOSQ DOM {bson["hosq-dom"]:.2f} µs. Each workload lists both libbson times.</p>
<p>In a separate <a href="data/dom-utf8-probes.csv" download>text check</a>, the four libraries above accepted all 42 modified inputs per format. yyjson and toml++ rejected them. Glaze generic rejected them in JSON and accepted them in TOML, YAML, MessagePack and CBOR. The generic comparison follows those results. Default HOSQ rejected all 42 per format. HOSQ with validation off accepted them. We changed one byte to <code>0xff</code> at the beginning, middle or end of a name or dictionary key across seven seeds. Timings use only valid inputs.</p></details>'''


def utf8_study(times):
    """Use the main CPU medians for both settings and the shared Glaze series."""
    formats = [f for f in FORMATS if supported(f, "hosq-trusted")]
    cases = list(CASES)
    results = {}
    for fmt in formats:
        for case in cases:
            row = times[f"{case}/read/{fmt}"]
            on, off = row["hosq"], row["hosq-trusted"]
            results[fmt, case] = on, off, row["glaze"], 100 * (off / on - 1)

    def table(title, label, entries):
        rows = []
        for name, (on, off, glaze, change) in entries:
            cells = "".join(f"<td>{t:.{4 if t < 1 else 2}f}</td>" for t in (on, off, glaze))
            rows.append(f'<tr><th scope="row">{name}</th>{cells}<td>{change:+.2f}%</td></tr>')
        return f'''<div class="table-scroll" tabindex="0" role="region" aria-label="{title}">
<table class="utf8-times"><thead><tr><th scope="col">{label}</th><th scope="col">HOSQ on</th><th scope="col">HOSQ off</th>
<th scope="col">Glaze</th><th scope="col">Off vs on</th></tr></thead>
<tbody>{"".join(rows)}</tbody></table></div>'''

    preview = table("Long Unicode text", "Format",
                    [(FORMATS[f], results[f, "long-unicode"]) for f in formats])
    full = []
    for fmt in formats:
        grid = table(FORMATS[fmt], "Workload", [(case, results[fmt, case]) for case in cases])
        full.append(f'<details class="utf8-format"><summary>{FORMATS[fmt]} · all {len(cases)} workloads</summary>{grid}</details>')
    return f'''<details class="study" id="utf8"><summary>UTF-8 validation in typed reads</summary>
<p>Both JSON readers check text. For TOML, YAML, MessagePack, CBOR and BSON, the comparison uses valid input, HOSQ <code>disable&lt;check_utf8&gt;</code> and Glaze’s standard reader. FlexBuffers has no Glaze adapter. The tables below measure the cost of HOSQ validation separately.</p>
<details class="utf8-format"><summary>How we checked the validation policies</summary>
<p>We changed one byte to <code>0xff</code> at the start, middle or end of a text value and a dictionary key across seven seeds in a separate Glaze 9.1.0 check on 2026-12-15. HOSQ defaults rejected all 42 probes per format. Glaze 9.1.0 rejected 42 in JSON and zero in each of the other five formats. These probes cover the <code>long-unicode</code> value and <code>translation-map</code> key paths only. The readers can still differ on other errors, duplicate keys and how they store results. The earlier <a href="data/typed-utf8-2026-12-15.csv.gz" download>three-format elapsed-time study</a> used the previous string and vector model with a separate timer and contributes no samples to this table. Keep validation enabled for untrusted input.</p></details>
<p><strong>Long Unicode strings</strong> · <code>long-unicode</code> · median CPU µs per document. A negative change means less time with the HOSQ check off. Percentages use unrounded medians.</p>
{preview}
{"".join(full)}
<p><a href="index.html?op=read&amp;pair=typed#formats">Open typed reads →</a> · <a href="../api.html#utf8">Configure the reader</a> · <a href="data/utf8-probes.csv" download>Probe results ↓</a> · <a href="data/samples.csv.gz" download>CPU samples ↓</a></p></details>'''


def writer_study(times):
    def grid(pair, title):
        rows = []
        for fmt, name in FORMATS.items():
            choice = comparison(fmt, "write", pair)
            peer, source = choice["peer"], choice["source"]
            row = times[f"long-unicode/write/{fmt}"]
            if peer not in row:
                continue
            default = row[source.removesuffix("-write-trusted")]
            off = row[source]
            rows.append(f'<tr><th scope="row">{name}</th><td>{default:.2f}</td><td>{off:.2f}</td>'
                        f'<td>{row[peer]:.2f}</td><td>{(off/default-1):+.1%}</td>'
                        f'<td>{row[peer]/off:.2f}×</td></tr>')
        return f'''<div class="table-scroll" tabindex="0" role="region" aria-label="{title} writes">
<table class="utf8-times"><thead><tr><th scope="col">{title}</th><th scope="col">HOSQ default</th>
<th scope="col">HOSQ off</th><th scope="col">Glaze</th><th scope="col">Change</th>
<th scope="col">Glaze / off</th></tr></thead><tbody>{"".join(rows)}</tbody></table></div>'''
    return f'''<details class="study" id="writer-utf8"><summary>UTF-8 validation in writes</summary>
<p>Glaze 9.1.0 preserved <code>0xff</code> in all 264 <a href="data/writer-utf8-probes.csv" download>invalid text probes</a>. We tested keys and values at three positions in 5- and 4,096-byte strings, with and without a quote, across six typed and five generic adapters. Only valid text enters timings. Both Glaze comparisons select <code>Writer&lt;disable&lt;check_utf8&gt;&gt;</code> for HOSQ, including JSON.</p>
<p><strong>long-unicode</strong> · median CPU µs per document. Change compares HOSQ off with its default. Negative means less time. Both writers start with prepared data and allocate a fresh output buffer.</p>
{grid("typed", "Typed")}
<details class="utf8-format"><summary>DOM vs Glaze generic</summary>
<p>HOSQ can already emit validated DOM strings without another check. Small changes between builds also reflect code layout and timing variation.</p>
{grid("generic", "DOM")}</details>
<p><strong>DOM vs format libraries.</strong> In a <a href="data/library-write-probes.csv" download>separate check on profile values</a>, rapidyaml, msgpack-cxx, libcbor, libbson and FlatBuffers each preserved the malformed byte in 12/12 probes. These columns select trusted HOSQ output. The probe covers profile values only. The document workloads can start from trees or views instead of records.</p>
<p><strong>UTF-8 differs.</strong> The yyjson writer preserved the byte in plain strings but not in the quoted cases. We prepared its test DOM with invalid Unicode allowed for this probe only. toml++ escaped a malformed byte as <code>\u00FF</code>. The JSON and TOML library columns show default writer timings for context. Neither is a validation-matched comparison. <a href="../api.html#writer-utf8">Configure the writer →</a></p></details>'''


def json_dom_peers(report, seeds, reps, site):
    """Only pair new DOM timings after checking the matrix's wire fingerprints."""
    fresh = ("hosq", "yyjson", "simdjson", "simdjson-copy")
    reuse = ("hosq-reuse", "simdjson-reuse", "simdjson-prepared")
    cases = (*CASES, "twitter", "irregular-tree")
    files = {"json-fresh.csv": fresh, "json-reuse.csv": reuse}
    if not any((report / name).exists() for name in files):
        return {}, ""
    contexts = [json.loads((report / "raw" / f"json-{i}.json").read_text())["context"]
                for i in range(seeds)]
    inputs, samples = {}, {}
    for name, libraries in files.items():
        with (report / name).open() as stream:
            seen = set()
            for r in csv.DictReader(stream):
                case, lib = r["case"], r["library"]
                seed, rep = int(r["seed"]), int(r["repetition"])
                key = (case, lib, seed, rep)
                us = float(r["cpu_us"])
                if key in seen or not 0 < us < math.inf or int(r["iterations"]) < 1:
                    raise ValueError(f"Invalid JSON sample {key}")
                seen.add(key)
                wire = (r["wire_fingerprint"], r["input_bytes"], r["sha256"])
                if inputs.setdefault((case, seed), wire) != wire:
                    raise ValueError(f"JSON input changed for {key}")
                if case in CASES:
                    ctx = contexts[seed]
                    if wire[:2] != (ctx[f"wire-{case}"], ctx[f"bytes-{case}"]):
                        raise ValueError(f"Matrix input differs for {key}")
                samples.setdefault((case, lib), {}).setdefault(wire[2], []).append(us)
            if seen != {(c, lib, s, r) for c in cases for lib in libraries
                        for s in range(seeds) for r in range(reps)}:
                raise ValueError(f"Incomplete JSON comparison in {name}")
    if len(samples["twitter", "hosq"]) != 1:
        raise ValueError("Expected fixed bytes for twitter")
    trees = []
    for i in range(seeds):
        data = tree(i)
        sha = hashlib.sha256(data).hexdigest()
        if inputs["irregular-tree", i][1:] != (str(len(data)), sha):
            raise ValueError(f"Unexpected irregular tree for seed {i}")
        trees.append((i, len(data), sha))
    # Keep the original Linux JSON download URLs stable.
    prefix = "x86-64-" if site != SITE else ""
    downloads = "data/" + prefix
    for name in files:
        shutil.copyfile(report / name, SITE / "data" / (prefix + name))

    def aggregate(case, lib):
        medians = (median(v) for v in samples[case, lib].values())
        # Different-sized trees must contribute equally to each paired ratio.
        return geometric_mean(medians) if case == "irregular-tree" else median(medians)

    times = {case: {lib: aggregate(case, lib) for lib in (*fresh, *reuse)}
             for case in cases}
    with (SITE / "data" / (prefix + "json-dom-medians.csv")).open("w", newline="") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(["case", *fresh, *reuse])
        writer.writerows((case, *row.values()) for case, row in times.items())

    def row(case):
        values = times[case]
        cells = "".join(f"<td>{us:,.5g}</td>" for us in values.values())
        return f'<tr id="dom-{case}"><th scope="row">{case}</th>{cells}</tr>'

    def group(label, names):
        return (f'<tr><th colspan="8">{label}</th></tr>' + "".join(map(row, names)))

    def tree_row(seed, size, sha):
        h, yy, simd, copy = (median(samples["irregular-tree", lib][sha]) for lib in fresh)
        return (f'<tr><th scope="row">{seed}</th><td>{size:,}</td>'
                f'<td>{h:.2f}</td><td>{yy:.2f}</td><td>{simd:.2f}</td><td>{copy:.2f}</td>'
                f'<td>{yy/h:.2f}×</td><td>{simd/h:.2f}×</td></tr>')

    table = f'''<details class="study" id="json-peers"><summary>JSON DOM reads with simdjson and yyjson</summary>
<p>CPU µs per document. Lower is faster. We show medians except for the tree, where we combine per-seed medians as explained below. Within each setup the readers run in the same process on identical bytes, in randomly interleaved repetitions. All validate UTF-8 and build the entire DOM. We check serialized values and member order outside timing. Deferred access costs are excluded.</p>
<div class="table-scroll" tabindex="0" role="region" aria-label="JSON DOM reads by parser and input setup">
<table class="input-study json-peers"><thead><tr><th rowspan="2" scope="col">Workload</th>
<th colspan="4" scope="colgroup">Fresh · caller supplies no padding</th>
<th colspan="2" scope="colgroup">Reuse + copy</th><th scope="col">Prepared</th></tr>
<tr><th scope="col">HOSQ</th><th scope="col">yyjson</th><th scope="col">simdjson<br>unpadded</th><th scope="col">simdjson<br>copy</th>
<th scope="col">HOSQ</th><th scope="col">simdjson</th><th scope="col">simdjson</th></tr></thead><tbody>
{group("Nested structures · JSON DOM only", ["irregular-tree"])}
{group("Reference · excluded from averages", ["twitter"])}
{group("Documents · P0", (*SCHEMAS, *GEOGRAPHIC))}
{group("Controlled profiles", PROFILES)}
</tbody></table></div>
<details class="utf8-format"><summary>Irregular tree · fresh DOM by seed</summary>
<p>The <a href="{REPO}/blob/dev/bench/json_dom/irregular_tree.py">generator</a> varies branch sizes, key names and numeric ranges across 16 levels. All keys and string values use printable ASCII without escapes. This separates nesting from the string work measured by <a href="escaped-text-read.html">escaped-text</a> and <a href="long-unicode-read.html">long-unicode</a>. Each row shows medians over {reps} repetitions on identical bytes. Ratios above 1× favor HOSQ. The simdjson ratio uses the unpadded API.</p>
<div class="table-scroll" tabindex="0" role="region" aria-label="Fresh irregular tree results by seed">
<table class="input-study"><thead><tr><th scope="col">Seed</th><th scope="col">Bytes</th>
<th scope="col">HOSQ µs</th><th scope="col">yyjson µs</th><th scope="col">simdjson<br>unpadded µs</th>
<th scope="col">simdjson<br>copy µs</th><th scope="col">yyjson / HOSQ</th><th scope="col">simdjson / HOSQ</th></tr></thead>
<tbody>{"".join(tree_row(*args) for args in trees)}</tbody></table></div></details>
<p><strong>Fresh.</strong> Timings include construction, parsing and destruction. HOSQ copies into a padded Document with JIT off. yyjson 0.12.0 uses default flags. The unpadded column uses simdjson 5.0.2 DOM <code>parse_unpadded</code>. The adjacent copy column uses <code>parse(data, size, true)</code>. Both API choices are fixed across workloads.</p>
<p><strong>Reuse + copy.</strong> HOSQ resets and assigns its Document. simdjson copies into a reusable parser. The last column times simdjson with a reusable parser and an already padded string. It excludes input preparation and does not enter the ratios.</p>
<p>The 14 shuffled inputs match the format suite by seed, size and fingerprint. This paired run supplies the two JSON DOM read columns in the matrix. Individual workload pages retain their original multi-format run. Twitter keeps the <a href="https://github.com/simdjson/simdjson/blob/d809a72c15b21f1bea31da08134e5c7f66abf836/jsonexamples/twitter.json">original bytes</a>. Its median covers {seeds * reps} repetitions.</p>
<p>Full reference JSON · Tree (seed 0) {reference_links("irregular-tree")} · Twitter {reference_links("twitter")}</p>
<p><strong>Irregular tree.</strong> Each of the {seeds} seeds generates a different document with plain ASCII keys and strings. The tree row uses the geometric mean of the per-seed medians, so its ratios equal the geometric means of ratios on matching inputs. It counts once in the 15-case JSON DOM read mean. The standard 14 and P0 exclude it.</p>
<p class="matrix-note"><a href="{downloads}json-dom-medians.csv" download>JSON times ↓</a> · <a href="{downloads}json-fresh.csv" download>Fresh samples ↓</a> · <a href="{downloads}json-reuse.csv" download>Reuse samples ↓</a> · <a href="{REPO}/blob/dev/bench/json_dom/README.md#matrix-comparison">Reproduce</a></p></details>'''
    return times, table


def catalog(conditions, seeds, reps, min_time, rows, input_study, peers, peer_table):
    times = {}
    for r in rows:
        if r["median_cpu_us"] != "N/A":
            key = f'{r["case"]}/{r["operation"].removesuffix("-fresh")}/{r["format"]}'
            times.setdefault(key, {})[r["library"]] = float(r["median_cpu_us"])
    matrix = json.dumps(dict(formats=FORMATS, references=REFERENCES, names=NAMES, times=times, peers=peers,
                             pairs={f"{op}/{pair}": {f: comparison(f, op, pair) for f in FORMATS}
                                    for op in ("read", "write")
                                    for pair in ("typed", "generic", "native", "internal")},
                             groups=[list(SCHEMAS), list(GEOGRAPHIC), list(PROFILES)]),
                        separators=(",", ":")).replace("<", r"\u003c")
    entries = {}
    for case, desc in CASES.items():
        routes = "".join(f'<a aria-label="{op.title()} {case}" href="{case}-{op}.html">{op.title()}</a>'
                         for op in ("read", "write"))
        entries[case] = (f'<li><div><strong>{case}</strong><span>{desc}</span><small>JSON · {reference_links(case)}</small></div>'
                       f'<div class="case-links">{routes}</div></li>')
    body = f'''<header class="report-heading" id="formats">
<div><p class="eyebrow">Performance / {len(FORMATS)} formats · {len(CASES)} standard workloads{" + seeded JSON tree and Twitter" if peers else ""}</p>
<h1>Format benchmarks</h1></div>
</header>
<p class="conditions">{conditions} · Fresh results · JSON JIT off</p>
<nav class="report-links" aria-label="Benchmark sections">
<a href="#summary">Read &amp; write summary</a><a href="#cases">Workloads</a>
<a href="#studies">Detailed comparisons</a><a href="#method">Method</a><a href="#reproduce">Data &amp; reproduction</a></nav>
<section id="overview" aria-label="Benchmark comparison" hidden>
<form id="controls" autocomplete="off">
<fieldset><legend>Operation</legend>
<label><input type="radio" name="op" value="read" checked>Read</label>
<label><input type="radio" name="op" value="write">Write</label></fieldset>
<label class="compare-label">Compare
<select name="pair">
<option value="native">HOSQ DOM vs format libraries</option>
<option value="typed">HOSQ typed vs Glaze typed</option>
<option value="generic">HOSQ DOM vs Glaze generic</option>
<option value="internal">HOSQ DOM vs HOSQ typed</option>
</select></label>
<fieldset><legend>Show</legend>
<label><input type="radio" name="unit" value="ratio" checked>Ratio</label>
<label><input type="radio" name="unit" value="time">Time (µs)</label></fieldset>
</form>
<div class="matrix-caption"><p id="interpret" aria-live="polite"></p>
<div class="matrix-key"><span class="gain">Faster</span><span class="even">Within 1%</span><span class="loss">Slower</span></div></div>
<div class="table-scroll" role="region" aria-label="All workloads by format" tabindex="0">
<table id="matrix" aria-describedby="interpret caveat"></table></div>
<p class="matrix-note" id="caveat"></p>
<p class="matrix-note">Ratios use the geometric mean of per-workload ratios, with equal weight for each workload in a group. Wins count any lower time, including cells within 1%. Small differences can vary across runs. A dash means no measurement.</p>
<p class="matrix-note">Start with Documents (P0). The seven controlled profiles share a 512-record schema. They isolate different costs and account for half of the standard 14, including three long-string cases.</p>
</section>
<script type="application/json" id="measurements">{matrix}</script>
<script src="compare.js" defer></script>
<h2 id="summary">Read and write summary</h2>
<p>Reads match the observed UTF-8 policy of each peer. Both Glaze write comparisons use trusted UTF-8. Format-library writes select trusted HOSQ output except for JSON and TOML, where validation differs. Each ratio is the geometric mean of competitor time divided by HOSQ time. Above 1× favors HOSQ. In every format, P0 contains five document schemas and two geographic datasets. The standard row adds the seven profiles.</p>
<div class="table-scroll" tabindex="0" role="region" aria-label="Read and write ratios by format">
<table class="summary-matrix">
<thead><tr><th rowspan="2" scope="col">Format</th>
<th colspan="2" scope="colgroup">Typed vs<br>Glaze typed</th>
<th colspan="2" scope="colgroup">DOM vs<br>Glaze generic</th>
<th colspan="2" scope="colgroup">DOM vs<br>library</th>
<th rowspan="2" scope="col">Library</th></tr>
<tr>{'<th scope="col">Read</th><th scope="col">Write</th>' * 3}</tr></thead>
<tbody>{overview(times, peers)}</tbody></table></div>
<p class="matrix-note">* libbson and FlatBuffers read into borrowed views. BSON reads include the additional value check described under <a href="#dom-utf8">DOM UTF-8</a>. Compare their costs with a full DOM only when either representation meets your needs. Dashes indicate unavailable adapters.</p>
<h2 id="studies">Detailed comparisons</h2>
{peer_table}
{input_study}
{dom_utf8_study(times)}
{utf8_study(times)}
{writer_study(times)}
<details class="study" id="cases"><summary>Workloads and input files</summary>
<h3>Document schemas</h3>
<p>The Pretty and Compact links show the full JSON before key shuffling. These copies are for inspection only. The timed inputs come from the fixture generators.</p>
<p>These five synthetic workloads vary the document shape, field names, value types and size. Compare implementations within a row of one workload. Each result page includes its schema, a fixture excerpt and the timed operations.</p>
<ul class="bench-cases">{"".join(entries[c] for c in SCHEMAS)}</ul>
<h2 id="real-json">Geographic data</h2>
<p>All seven formats use these two public datasets. Outside JSON, the Natural Earth generator encodes integral coordinates, bounds and zoom levels as floating-point values to match the schema. See the <a href="{REPO}/blob/dev/bench/README.md#large-json-documents">sources, licenses and transformations</a>.</p>
<ul class="bench-cases">{"".join(entries[c] for c in GEOGRAPHIC)}</ul>
<h2 id="types">Controlled record profiles</h2>
<p>These seven microbenchmarks hold the schema fixed at 512 records and vary the values. Use them to isolate the cost of long strings, escaping or numeric arrays.</p>
<ul class="bench-cases">{"".join(entries[c] for c in PROFILES)}</ul>
</details>
<details class="study" id="method"><summary>Measurement method</summary>
<p>Each seed shuffles object keys in the seven document workloads and record fields in the seven controlled profiles while preserving values and array order. The runner re-encodes these documents before timing, removing JSON indentation and line breaks. Readers for a given format share the same input bytes. Typed writers emit schema order. Correctness checks run outside timing.</p>
<p>These are steady-state, in-memory CPU times for one document. Each iteration uses a fresh result or output buffer. File I/O, fixture generation and subsequent application queries are outside the timed loop. Google Benchmark interleaves repetitions. The comparison is specific to these inputs and adapters.</p>
<p>For the standard suite we take the median CPU time across repetitions on each distinct input, then the median across inputs. Each result page also shows the distribution of per-input medians. Glaze 9.1.0 supports typed BSON. Generic BSON and both FlexBuffers adapters are unavailable in that version. The JSON comparison includes nlohmann/json and yyjson 0.12.0.</p>
<h3 id="tradeoffs">What each reader builds</h3>
<p>Both typed readers start with the same bytes and destroy the result inside the timer. HOSQ copies input into a fresh <code>Document</code>. Its records expose <code>std::string_view</code> and <code>std::span</code>. Glaze reads the supplied input into records with <code>std::string</code> and <code>std::vector</code>. For <code>translation-map</code>, HOSQ builds a sequence of pairs and Glaze builds an ordered <code>std::map</code>. HOSQ DOM and Glaze generic build dynamic documents. The format libraries use their own representations. In particular, libbson and FlatBuffers validate borrowed bytes and return a view. A view can avoid building a tree. For writes, results depend on whether the adapter starts from records, a tree or a view. Open any workload for its exact contract.</p>
<p>Each HOSQ read creates a fresh <code>Document&lt;T&gt;</code>. The timer includes copying the input, adding 64 zero bytes, parsing and destroying the document. The JSON DOM reader can use that padded storage directly. Later access to deferred values is outside timing. The DOM uses 16-byte nodes for containers, keys and scalar values. String bytes and spare capacity are additional. The JSON reader runs without JIT in this build. It preserves repeated members in order by default. Use <a href="../dom.html#node-capacity"><code>check_duplication</code></a> to reject duplicate keys. The default YAML, CBOR, MessagePack, BSON and FlexBuffers DOM readers also preserve repeated keys. TOML rejects redefinitions.</p>
<p>The format benchmark compiles both the C++ adapters and <code>yyjson.c</code> with <code>-O3 -DNDEBUG</code>. With read flags set to zero, <a href="https://github.com/ibireme/yyjson/blob/0.12.0/src/yyjson.c">yyjson 0.12.0</a> copies the input, adds four zero bytes and allocates a separate value array. The timer includes <code>yyjson_doc_free</code>. Strings refer to the input copy.</p>
</details>
<details class="study" id="reproduce"><summary>Downloads and reproduction</summary>
<p><a href="data/summary.csv" download>Suite medians (CSV)</a> · <a href="data/samples.csv.gz" download>All samples (CSV.gz)</a></p>
<h3>Reproduce the run</h3>
<figure class="listing"><figcaption><span>All formats and input profiles</span><span class="language">Shell</span></figcaption>
<pre tabindex="0"><code class="language-sh"><span class="fn">nix</span> run .#bench-report -- ./build/bench-report \\
  <span class="flag">--seeds</span> <span class="num">{seeds}</span> <span class="flag">--repetitions</span> <span class="num">{reps}</span> <span class="flag">--min-time</span>=<span class="num">{min_time}</span></code></pre></figure>
<p>Each sample includes the seed, input fingerprint, iteration count and CPU time. See the <a href="{REPO}/tree/dev/bench">benchmark suite</a> for fixtures and implementations.</p>
</details>
<details class="study" id="json-dom"><summary>Archive · Apple M3 Max studies</summary>
{json_lifecycle_study()}
<h3>Separate JSON DOM studies</h3>
<p>For a comparison with yyjson and simdjson, see the <a href="https://github.com/CLI20-dev/hosq/blob/dev/bench/json_dom/README.md">full-document results and methodology</a>. The archived comparison uses yyjson 0.5.1 and simdjson 5.0.2. The runner also supports separate fresh and reused parser runs.</p>
<p>In a separate <a href="https://github.com/CLI20-dev/hosq/pull/49">Apple M3 Max experiment</a>, both HOSQ variants parsed the same 286-byte <code>service-config</code> document with a fixed reader and borrowed input. Times are nanoseconds per document. Lower is faster.</p>
<div class="table-scroll" tabindex="0" role="region" aria-label="JSON DOM construction time"><table>
<thead><tr><th scope="col">Storage</th><th scope="col">Fresh</th><th scope="col">Reused</th></tr></thead>
<tbody>
<tr><th scope="row"><a href="../dom.html#static-dom"><code>StaticDom&lt;64&gt;</code></a></th><td>117.83 ns</td><td>115.35 ns</td></tr>
<tr><th scope="row"><a href="../dom.html#reuse"><code>Dom</code></a></th><td>142.87 ns</td><td>117.81 ns</td></tr>
</tbody></table></div>
<p>Reuse calls <code>reset()</code> before parsing. The dynamic reuse case reserves 64 nodes before timing. Each figure is the median of 12 process medians. Results depend on the input. The dynamic DOM was faster on the larger GeoNames control.</p>
<h2 id="other">Other benchmarks</h2>
<ul><li><a href="{REPO}/tree/dev/bench/comparison">JSON-specific workloads</a>, including field selection, pretty input and DOM access.</li>
<li><a href="{REPO}/tree/dev/bench/compile_time">Compile-time measurements</a> for schema decoding.</li>
<li><a href="{REPO}/tree/dev/bench/performance">Local benchmarks</a> for revision comparisons.</li>
<li>Earlier results from <a href="{REPO}/blob/dev/docs/benchmarks/format-comparison-2026-12-07.md">the seven-format comparison</a> (<a href="format-comparison-2026-12-07.csv">CSV</a>) and <a href="{REPO}/blob/dev/docs/benchmarks/fast-reader-2026-11-30.md">the JSON reader study</a>.</li></ul></details>'''
    return page("Format benchmarks", body, [("formats", "Overview"),
                *([("json-peers", "JSON DOM reads")] if peers else []),
                ("json-inputs", "JSON layouts"), ("summary", "Read and write summary"),
                ("dom-utf8", "DOM UTF-8"), ("utf8", "Typed UTF-8"), ("writer-utf8", "Writer UTF-8"), ("cases", "Workloads"),
                ("method", "Method"), ("json-dom", "JSON DOM studies"),
                ("reproduce", "Reproduce"), ("other", "Other benchmarks")])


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
    decoded = ""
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
        elif case in ("long-ascii", "long-escaped"):
            name = record["name"]
            # Cut at the same entry boundary in both renderings.
            end = r'HTTP/1\.1["\]] [0-9]+ [0-9-]+[ \n]'
            record["name"] = name[:list(re.finditer(end, name))[1].end()]
            notes.append("The name shows the first two complete access log entries.")
        elif case != "escaped-text" and len(record["name"]) > 160:
            name = record["name"]
            record["name"] = name[:160]
            notes.append(f"The name is shortened to the first 160 characters of {len(name.encode()):,} bytes.")
        if case in ("long-escaped", "escaped-text"):
            decoded = ('<figure class="listing"><figcaption>Decoded <code>name</code></figcaption>'
                       f'<pre tabindex="0"><code>{escape(record["name"], quote=False)}</code></pre></figure>')
        if len(record["scores"]) > 8:
            scores = record["scores"]
            record["scores"] = scores[:8]
            notes.append(f"The scores array shows the first 8 of {len(scores)} integers.")
    else:
        notes.append("The example contains the complete configuration.")
    if case in GEOGRAPHIC:
        source = f'<a href="{REPO}/blob/dev/bench/read/json/{case}/input.json">Full JSON fixture</a>'
    else:
        generator = "workloads/fixtures.py" if case in SCHEMAS else f"cases/{case}.hh"
        source = (f'<a href="{REPO}/blob/dev/bench/{generator}">Input definition</a> · '
                  f'<a href="{REPO}/blob/dev/bench/README.md#benchmark-inputs">Generate all formats</a> · '
                  f'<a href="{REPO}/blob/dev/bench/inputs.sha256">SHA-256</a>')
    return f'''<h2 id="example">Document example</h2>
<p>The JSON fixture shows the document shape shared by all seven formats. {" ".join(notes)}</p>
<figure class="listing"><figcaption><span>{case}</span><span class="language">JSON</span></figcaption>
<pre tabindex="0"><code class="language-json">{highlight_json(doc)}</code></pre></figure>
{decoded}<p>Full reference JSON · {reference_links(case)}<br>{source}</p>'''


def result(case, op, rows, conditions, sizes):
    values = {(r["format"], r["library"]): float(r["median_cpu_us"]) for r in rows
              if r["median_cpu_us"] != "N/A"}
    heading = op.title()
    schema = case in SCHEMAS or case in GEOGRAPHIC
    models = dict(READ_TYPES if op == "read" or schema else WRITE_TYPES)
    if schema:
        plain = "".join(part.title() for part in case.split("-"))
        models.update(hosq=plain + "Fields", glaze=plain)
        models["yyjson-typed"] = plain
    source_dir = "workloads" if schema else "cases"
    case_notes = ""
    if case == "escaped-text":
        case_notes = ("<p>Each of the 512 ASCII manifests has a different escape sequence. "
                      "Quotes, backslashes, tabs and line feeds account for 37.46% of the "
                      "decoded name bytes. The benchmark treats each manifest as a string. "
                      "Only the fixture verifier parses the inner JSON.</p>")
    elif case in ("long-ascii", "long-escaped"):
        other = "long-ascii" if case == "long-escaped" else "long-escaped"
        case_notes = (f'<p>Compare <a href="{other}-{op}.html">{other}</a> on the same 22,929 '
                      'synthetic access log entries. Each 4 KiB string ends at an entry boundary. '
                      'Only the request delimiters and line separators change. Quoting the request '
                      'and ending each line with a newline adds 68,787 bytes to the JSON input.</p>')
    elif case == "translation-map":
        case_notes = "<p>Each dictionary key is a string. HOSQ stores key/value pairs in <code>hosq::MappingValue</code>, and the Glaze model uses <code>std::map&lt;std::string, std::string&gt;</code>. Read time includes constructing those containers.</p>"
    elif case == "station-window":
        case_notes = "<p>HOSQ exposes two integer spans and one double span. Glaze stores vectors. For CBOR, the Glaze writer exposes the same vector-backed data through a range that emits ordinary CBOR arrays.</p>"
    if case in GEOGRAPHIC and op == "read":
        case_notes = (f'<p><strong>yyjson + C++</strong> includes parsing, copying all fields into the same '
                      f'owning C++ model as Glaze typed and freeing both results. The yyjson column measures '
                      f'only the immutable DOM, including its release. <a href="{REPO}/blob/dev/bench/workloads/yyjson_typed.hh">Extraction code</a></p>')
    if case == "natural-earth":
        case_notes += ("<p>Outside JSON, whole-number coordinates, bounds and zoom levels are "
                       "encoded as floating-point values. The Glaze CBOR writer uses ordinary "
                       "arrays for coordinates and bounding boxes.</p>")
    models["hosq-dom-trusted"] = models["hosq-dom"]
    models["hosq-trusted"] = models["hosq"]
    models["hosq-dom-write-trusted"] = models["hosq-dom"]
    models["hosq-write-trusted"] = models["hosq"]
    models["libbson-utf8"] = "BsonView"
    headers = []
    labels = labels_for(case, f"{op}-fresh")
    for label in labels:
        name = NAMES[label]
        model = models.get(label)
        if op == "write" and (not schema or case in ("station-window", "natural-earth")) and label == "glaze":
            name += "<small>type by format</small>"
        elif model:
            name += f"<small><code>{model}</code></small>"
        headers.append(f'<th scope="col">{name}</th>')
    peer = "write" if op == "read" else "read"
    table = []
    for fmt, name in FORMATS.items():
        fastest = min(value for (key, lib), value in values.items() if key == fmt and lib not in CONTROLS)
        precision = time_precision(values, fmt)
        cells = []
        for label in labels:
            lib = REFERENCES[fmt] if label == "reference" else label
            value = values.get((fmt, lib))
            if value is None:
                cells.append('<td aria-label="Unavailable">—</td>')
                continue
            timing = f"{value:,.{precision}f}"
            if label not in CONTROLS and value == fastest:
                timing = f'<strong class="fastest">{timing}</strong>'
            library = f'<small>{library_name(lib)}</small>' if label == "reference" else ""
            if (op == "read" or schema) and label == "reference":
                library += f'<small><code>{REFERENCE_READ_TYPES[fmt]}</code></small>'
            elif op == "write" and (not schema or case in ("station-window", "natural-earth")) and label == "glaze":
                model = models["glaze"]
                if fmt == "cbor":
                    model = {"station-window": "StationColumns&lt;OrdinaryCborArray&gt;",
                             "natural-earth": "LandCollection&lt;OrdinaryCborArray&lt;double&gt;&gt;"
                             }.get(case, "OrdinaryCborDoc")
                library = f'<small><code>{model}</code></small>'
            cells.append(f'<td>{timing}{library}</td>')
        table.append(f'<tr><th scope="row">{name}<small>{sizes[fmt, case]:,} B</small></th>{"".join(cells)}</tr>')
    note = ("Reads include creating and destroying the result. libbson and FlatBuffers validate the bytes and return a borrowed view. The other format-specific readers build a document tree."
            if op == "read" else
            "Writes include allocating a fresh output buffer. HOSQ DOM, Glaze generic and yyjson serialize a prepared document. The other format-specific writers start from prepared C++ records, including any tree or builder construction in the timed operation.")
    if schema and op == "write":
        note = ("The typed writers start from populated C++ models. The DOM writers serialize a prepared native document. "
                "libbson and FlatBuffers traverse a verified view to rebuild a fresh output. Each timing includes output allocation and release.")
    routes = " ".join(f'<a href="{c}-{op}.html">{c}</a>' for c in CASES if c != case)
    basename = f"{case}-{op}"
    layout_note = ('The <a href="index.html#writer-utf8">Glaze comparisons</a> use HOSQ UTF-8 off. '
                   'Format-library writes select trusted HOSQ output except for JSON and TOML, '
                   'where validation differs. Bold marks the lowest default time.')
    if op == "read":
        layout_note = ("The JSON input is compact with shuffled keys. "
                       "HOSQ returns string views and read-only spans backed by the document. "
                       "Glaze returns strings and vectors.")
        layout_note += (' <a href="index.html?pair=typed&amp;op=read#formats">Matched typed reads</a> '
                        'use HOSQ typed for JSON and HOSQ typed · UTF-8 off for the other five Glaze formats. '
                        'All HOSQ reads include the input copy and result destruction. The <a href="index.html#dom-utf8">DOM UTF-8 comparison</a> uses UTF-8 off for YAML, MessagePack, CBOR and FlexBuffers, and libbson + UTF-8 for BSON. Glaze generic follows the typed policy where supported. Bold marks the lowest default time. '
                        '<a href="index.html#utf8">Validation policy</a>')
        if case in JSON_DOCUMENTS:
            layout_note += ' <a href="index.html#json-inputs">Compare the original file.</a>'
    body = f'''<nav class="case-links" aria-label="Benchmark navigation"><a href="index.html?op={op}#formats">All results</a><a href="{case}-{peer}.html">{peer.title()} this profile</a></nav>
<h1>{heading} · {case}</h1>
<p class="lead">{CASES[case]}</p><p class="conditions">{conditions}</p>
<h2 id="measurements">Median {op} time</h2>
<p>Microseconds per document. Lower is faster. Input sizes use seed 0. {layout_note}</p>
<div class="table-scroll" role="region" tabindex="0" aria-label="{heading} times in microseconds per document"><table class="bench-matrix">

<thead><tr><th scope="col">Format<small>Input size</small></th>{"".join(headers)}</tr></thead>
<tbody>{"".join(table)}</tbody></table></div>
<p><a href="data/{basename}.csv" download>Download {op} times (CSV)</a> · <a href="{REPO}/blob/dev/bench/{source_dir}/{case}.hh">Input profile source</a></p>
<p>{note}</p>
{case_notes}
<h2 id="comparison">{heading} time by format</h2>
<figure class="chart"><figcaption>Median CPU time in µs per document · log scale · faster to the left</figcaption>
{chart(values, labels)}</figure>
<h2 id="distribution">Variation across inputs</h2>
<details><summary>Show the {op} histogram</summary>
<figure class="distribution"><img loading="lazy" src="plots/{basename}.png" width="1260" height="1400" alt="Histograms by format. The horizontal axis gives CPU time and the vertical axis counts distinct inputs at each time."></figure></details>
{example(case)}
{yyjson_timing(op, schema)}
<h2 id="profiles">More {op} benchmarks</h2>
<nav class="case-links" aria-label="Other {op} profiles">{routes}</nav>'''
    return page(f"{heading} · {case}", body, [("measurements", "Measurements"), ("comparison", "Chart"),
                ("distribution", "Variation across inputs"), ("example", "Document example"),
                ("profiles", "More profiles")], detail=True)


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


def publish_samples(raw, seeds, site):
    with (
        (site / "data/samples.csv.gz").open("wb") as output,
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
    parser.add_argument("--x86-report", type=Path, help="Complete paired Linux report for the ARM64 suite")
    parser.add_argument("--min-time", required=True)
    parser.add_argument("--x86-platform", help="Linux hardware, compiler and flags")
    args = parser.parse_args()
    if bool(args.x86_report) != bool(args.x86_platform):
        parser.error("--x86-report and --x86-platform must be supplied together")
    if args.x86_report:
        check_pair(args.report, args.x86_report)
    publish(args.report, args.platform, args.min_time, SITE, dual=bool(args.x86_report))
    if args.x86_report:
        publish(args.x86_report, args.x86_platform, args.min_time, SITE / "x86-64", dual=True)
        (SITE / "linux-x86-64.html").write_text('''<!doctype html>
<html lang="en"><head>
<meta charset="utf-8">
<title>Linux x86-64 · HOSQ benchmarks</title>
<script>location.replace("x86-64/index.html" + location.search + (location.hash || "#json-peers"))</script>
</head><body><a href="x86-64/index.html#json-peers">Linux x86-64 benchmarks</a></body></html>
''')


def check_pair(arm, linux):
    """Never switch to a different fixture or repetition policy under the same label."""
    def signatures(report, backends):
        result = {}
        for file in (report / "raw").rglob("*-*.json"):
            run = json.loads(file.read_text())
            ctx = run["context"]
            inputs = {k: v for k, v in ctx.items() if k.startswith(("wire-", "bytes-"))}
            result[file.relative_to(report)] = (run["benchmarks"][0]["repetitions"], inputs)
        for name in ("json-fresh.csv", "json-reuse.csv"):
            with (report / name).open() as stream:
                rows = list(csv.DictReader(stream))
                used = {row["simd_backend"] for row in rows}
                if len(used) != 1 or not used <= backends:
                    raise ValueError(f"Unexpected simdjson backend in {report / name}")
                result[name] = {(r["case"], r["seed"], r["sha256"]) for r in rows}
        return result

    left = signatures(arm, {"arm64"})
    right = signatures(linux, {"westmere", "haswell", "icelake"})
    for key in left.keys() | right.keys():
        if left.get(key) != right.get(key):
            raise ValueError(f"Different inputs or repetitions between platforms in {key}")


def publish(report, platform, min_time, site, *, dual):
    site.mkdir(exist_ok=True)

    def save(name, html):
        linux = site != SITE
        if linux:
            # Both suites share guide pages, styles, scripts and archived probes.
            html = html.replace('href="../', 'href="../../')
            html = html.replace('href="data/x86-64-', 'href="../data/x86-64-')
            html = html.replace('<script src="', '<script src="../')
            shared = ("data/dom-utf8-probes.csv", "data/writer-utf8-probes.csv", "data/utf8-probes.csv",
                      "data/library-write-probes.csv", "data/typed-utf8-2026-12-15.csv.gz",
                      "data/json-lifecycle-2026-12-14.csv.gz", "format-comparison-2026-12-07.csv")
            for path in shared:
                html = html.replace(f'href="{path}"', f'href="../{path}"')
        if dual:
            arm_url, linux_url = (("../" + name, name) if linux else (name, "x86-64/" + name))
            links = "".join(f'<a href="{url}"' + (' aria-current="page"' if active else '') + f'>{label}</a>'
                            for url, active, label in [(arm_url, not linux, "ARM64 · macOS"),
                                                       (linux_url, linux, "x86-64 · Linux")])
            nav = f'<nav class="cpu" aria-label="Benchmark platform">{links}</nav>'
            html = html.replace('<main id="content">', '<main id="content">\n' + nav)
        (site / name).write_text(html)

    with (report / "summary.csv").open() as stream:
        reader = csv.DictReader(stream)
        rows = list(reader)
        fields = reader.fieldnames
    expected = {(fmt, case, f"{op}-fresh", REFERENCES[fmt] if lib == "reference" else lib)
                for case in CASES for fmt in FORMATS for op in ("read", "write")
                for lib in labels_for(case, f"{op}-fresh") if include_column(fmt, lib)}
    keys = {(r["format"], r["case"], r["operation"], r["library"]) for r in rows}
    if keys != expected or len(keys) != len(rows) or set(CASES) != {p.parent.name for p in (INPUTS / "json").glob("*/input.json")}:
        raise ValueError("Case or implementation coverage differs from the benchmark suite")
    for r in rows:
        fmt, lib = r["format"], r["library"]
        label = "reference" if lib == REFERENCES[fmt] else lib
        if supported(fmt, label) != (r["median_cpu_us"] != "N/A"):
            raise ValueError(f"Unexpected availability for {fmt}/{lib}")
    raw = report / "raw"
    sizes = {}
    for fmt in FORMATS:
        context = json.loads((raw / f"{fmt}-0.json").read_text())["context"]
        for case in CASES:
            sizes[fmt, case] = int(context[f"bytes-{case}"])
    first = json.loads((raw / "json-0.json").read_text())
    date = first["context"]["date"][:10]
    reps = first["benchmarks"][0]["repetitions"]
    seeds = len(list(raw.glob("json-*.json")))
    conditions = f"{escape(platform)} · {seeds} seeds × {reps} repetitions · {date}"
    (site / "plots").mkdir(exist_ok=True)
    (site / "data").mkdir(exist_ok=True)
    with (site / "data/summary.csv").open("w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=fields, lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    publish_samples(raw, seeds, site)
    for case in CASES:
        for op in ("read", "write"):
            part = [r for r in rows if r["case"] == case and r["operation"] == f"{op}-fresh"]
            name = f"{case}-{op}"
            shutil.copyfile(report / f"{name}-fresh.png", site / "plots" / f"{name}.png")
            with (site / "data" / f"{name}.csv").open("w", newline="") as stream:
                writer = csv.DictWriter(stream, fieldnames=fields, lineterminator="\n")
                writer.writeheader()
                writer.writerows(part)
            save(f"{name}.html", result(case, op, part, conditions, sizes))
    layouts = json_input_study(raw, seeds, reps, site)
    peers, table = json_dom_peers(report, seeds, reps, site)
    save("index.html", catalog(conditions, seeds, reps, escape(min_time), rows, layouts, peers, table))


if __name__ == "__main__":
    main()
