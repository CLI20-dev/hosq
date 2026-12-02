#!/usr/bin/env python3
"""Run schema-driven Read -> Validate -> Write -> Validate matrix across all 7 formats."""

from __future__ import annotations

import json
import math
import pathlib
import re
import subprocess
import sys
import tomllib
from collections import defaultdict
from dataclasses import dataclass
from typing import Any

import bson
import cbor2
import flatbuffers.flexbuffers as flexbuffers
import msgpack
import yaml

FORMATS = ["json", "toml", "msgpack", "bson", "cbor", "flexbuffers", "yaml"]


@dataclass(frozen=True)
class CodecProfile:
    """Positive data-model capabilities supported by a format + reference codec."""

    null: bool = True
    bytes: bool = True
    uint64_full: bool = True       # unsigned integers > INT64_MAX
    float64_wide: bool = True      # finite floats outside float32 range (> 3.4e38)
    non_finite_float: bool = True  # NaN / +/-Inf
    typed_key: bool = True         # non-string mapping keys (e.g. int64)
    unicode_key: bool = True       # non-ASCII UTF-8 mapping keys
    non_object_root: bool = True   # root value may be array/scalar
    duplicate_key: bool = False    # reserved for duplicate-key policy tests

    def capabilities(self) -> set[str]:
        return {
            name
            for name in (
                "null",
                "bytes",
                "uint64_full",
                "float64_wide",
                "non_finite_float",
                "typed_key",
                "unicode_key",
                "non_object_root",
                "duplicate_key",
            )
            if getattr(self, name)
        }


CODEC_PROFILES: dict[str, CodecProfile] = {
    "json": CodecProfile(bytes=False, non_finite_float=False, typed_key=False),
    "toml": CodecProfile(
        null=False,
        bytes=False,
        uint64_full=False,
        typed_key=False,
        non_object_root=False,
    ),
    "msgpack": CodecProfile(),
    "bson": CodecProfile(uint64_full=False, typed_key=False, non_object_root=False),
    "cbor": CodecProfile(),
    "flexbuffers": CodecProfile(
        typed_key=False,
        unicode_key=False,  # Python flatbuffers.flexbuffers encodes keys as ASCII
        uint64_full=False,  # Python flatbuffers.flexbuffers rejects uint64 > INT64_MAX
        float64_wide=False,  # Python flatbuffers.flexbuffers packs float vectors as f32
    ),
    "yaml": CodecProfile(bytes=False),
}

I64_MAX = (1 << 63) - 1


def required_capabilities(schema: dict[str, Any], data: Any, is_root: bool = True) -> set[str]:
    """Derive format-independent data-model capabilities required by a case."""
    req: set[str] = set()
    kind = schema["type"]
    if is_root and kind not in ("object", "mapping"):
        req.add("non_object_root")
    if kind == "null":
        req.add("null")
    elif kind == "bytes":
        req.add("bytes")
    elif kind == "uint64":
        if isinstance(data, int) and not isinstance(data, bool) and data > I64_MAX:
            req.add("uint64_full")
    elif kind == "float64":
        if isinstance(data, dict) and "$float" in data:
            req.add("non_finite_float")
        elif isinstance(data, (int, float)) and abs(float(data)) > 3.4e38:
            req.add("float64_wide")
    elif kind == "array":
        for item in data:
            req |= required_capabilities(schema["elem"], item, is_root=False)
    elif kind == "tuple":
        for elem_schema, item in zip(schema["elems"], data):
            req |= required_capabilities(elem_schema, item, is_root=False)
    elif kind == "object":
        for field in schema["fields"]:
            k = field["key"]
            if not k.isascii():
                req.add("unicode_key")
            if k in data:
                req |= required_capabilities(field["schema"], data[k], is_root=False)
    elif kind == "mapping":
        if schema["key"]["type"] != "string":
            req.add("typed_key")
        if isinstance(data, dict):
            for k, v in data.items():
                if isinstance(k, str) and not k.isascii():
                    req.add("unicode_key")
                req |= required_capabilities(schema["key"], k, is_root=False)
                req |= required_capabilities(schema["value"], v, is_root=False)
        else:
            for k, v in data:
                if isinstance(k, str) and not k.isascii():
                    req.add("unicode_key")
                req |= required_capabilities(schema["key"], k, is_root=False)
                req |= required_capabilities(schema["value"], v, is_root=False)
    return req


def materialize_py(schema: dict[str, Any], data: Any) -> Any:
    """Convert canonical JSON case data into native Python values (bytes, inf, dicts)."""
    kind = schema["type"]
    if kind == "bytes":
        return bytes.fromhex(data["$bytes"])
    if kind == "float64":
        if isinstance(data, dict) and "$float" in data:
            return float(data["$float"])
        return float(data)
    if kind == "array":
        return [materialize_py(schema["elem"], x) for x in data]
    if kind == "tuple":
        return [materialize_py(s, x) for s, x in zip(schema["elems"], data)]
    if kind == "object":
        return {
            f["key"]: materialize_py(f["schema"], data[f["key"]])
            for f in schema["fields"]
            if f["key"] in data
        }
    if kind == "mapping":
        if isinstance(data, dict):
            return {
                materialize_py(schema["key"], k): materialize_py(schema["value"], v)
                for k, v in data.items()
            }
        return {
            materialize_py(schema["key"], k): materialize_py(schema["value"], v)
            for k, v in data
        }
    return data


def toml_escape_str(s: str) -> str:
    out = ['"']
    for ch in s:
        if ch == "\\":
            out.append("\\\\")
        elif ch == '"':
            out.append('\\"')
        elif ch == "\n":
            out.append("\\n")
        elif ch == "\r":
            out.append("\\r")
        elif ch == "\t":
            out.append("\\t")
        elif ord(ch) < 0x20 or ord(ch) == 0x7F:
            out.append(f"\\u{ord(ch):04x}")
        else:
            out.append(ch)
    out.append('"')
    return "".join(out)


def toml_value(v: Any) -> str:
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, int):
        return str(v)
    if isinstance(v, float):
        if math.isnan(v):
            return "nan"
        if math.isinf(v):
            return "inf" if v > 0 else "-inf"
        s = repr(v)
        if "." not in s and "e" not in s and "E" not in s:
            s += ".0"
        return s
    if isinstance(v, str):
        return toml_escape_str(v)
    if isinstance(v, list):
        return "[" + ", ".join(toml_value(x) for x in v) + "]"
    if isinstance(v, dict):
        items = ", ".join(f"{toml_escape_str(k)} = {toml_value(val)}" for k, val in v.items())
        return "{" + items + "}"
    raise TypeError(f"Unsupported TOML value: {type(v)}")


def encode_toml(obj: dict[str, Any]) -> bytes:
    lines = [f"{toml_escape_str(k)} = {toml_value(v)}" for k, v in obj.items()]
    return ("\n".join(lines) + "\n").encode("utf-8")


class Yaml12Dumper(yaml.SafeDumper):
    """Keep strings such as '10e3' quoted when writing for a YAML 1.2 reader."""


Yaml12Dumper.add_implicit_resolver(
    "tag:yaml.org,2002:float",
    re.compile(r"^[-+]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)[eE][-+]?[0-9]+$"),
    list("-+0123456789."),
)


def ref_encode(fmt: str, value: Any) -> bytes:
    if fmt == "json":
        return json.dumps(value, ensure_ascii=False, allow_nan=False).encode("utf-8")
    if fmt == "toml":
        return encode_toml(value)
    if fmt == "msgpack":
        return msgpack.packb(value, use_bin_type=True)
    if fmt == "bson":
        return bson.encode(value)
    if fmt == "cbor":
        return cbor2.dumps(value)
    if fmt == "flexbuffers":
        return bytes(flexbuffers.Dumps(value))
    if fmt == "yaml":
        return yaml.dump(value, Dumper=Yaml12Dumper, allow_unicode=True, sort_keys=False).encode("utf-8")
    raise ValueError(f"Unknown format: {fmt}")


def ref_decode(fmt: str, raw: bytes) -> Any:
    if fmt == "json":
        return json.loads(raw.decode("utf-8"))
    if fmt == "toml":
        return tomllib.loads(raw.decode("utf-8"))
    if fmt == "msgpack":
        return msgpack.unpackb(raw, strict_map_key=False)
    if fmt == "bson":
        return bson.decode(raw)
    if fmt == "cbor":
        return cbor2.loads(raw)
    if fmt == "flexbuffers":
        return flexbuffers.Loads(raw)
    if fmt == "yaml":
        return yaml.safe_load(raw.decode("utf-8"))
    raise ValueError(f"Unknown format: {fmt}")


def semantic_equal(expected: Any, actual: Any, path: str = "$") -> str | None:
    if expected is None:
        return None if actual is None else f"{path}: expected None, got {actual!r}"
    if isinstance(expected, bool):
        if isinstance(actual, bool) and actual == expected:
            return None
        return f"{path}: expected bool {expected!r}, got {actual!r}"
    if isinstance(expected, int):
        if isinstance(actual, int) and not isinstance(actual, bool) and actual == expected:
            return None
        return f"{path}: expected int {expected!r}, got {actual!r}"
    if isinstance(expected, float):
        if not isinstance(actual, (int, float)) or isinstance(actual, bool):
            return f"{path}: expected float {expected!r}, got {actual!r}"
        af = float(actual)
        if math.isnan(expected):
            return None if math.isnan(af) else f"{path}: expected NaN, got {af!r}"
        if math.isinf(expected):
            return None if af == expected else f"{path}: expected {expected!r}, got {af!r}"
        return None if af == expected else f"{path}: expected {expected!r}, got {af!r}"
    if isinstance(expected, bytes):
        if isinstance(actual, (bytes, bytearray)) and bytes(actual) == expected:
            return None
        return f"{path}: expected bytes {expected.hex()}, got {actual!r}"
    if isinstance(expected, str):
        if isinstance(actual, str) and actual == expected:
            return None
        return f"{path}: expected str {expected!r}, got {actual!r}"
    if isinstance(expected, list):
        if not isinstance(actual, list) or len(actual) != len(expected):
            return f"{path}: expected list len {len(expected)}, got {actual!r}"
        for i, (e, a) in enumerate(zip(expected, actual)):
            diff = semantic_equal(e, a, f"{path}[{i}]")
            if diff:
                return diff
        return None
    if isinstance(expected, dict):
        if not isinstance(actual, dict) or set(actual.keys()) != set(expected.keys()):
            return f"{path}: expected keys {set(expected.keys())}, got {set(actual.keys()) if isinstance(actual, dict) else actual!r}"
        for k in expected:
            diff = semantic_equal(expected[k], actual[k], f"{path}.{k}")
            if diff:
                return diff
        return None
    return f"{path}: unsupported expected type {type(expected)}"


def check_rejection(runner: str, fmt: str, target: str, payload: bytes) -> str | None:
    proc = subprocess.run([runner, fmt, target], input=payload, capture_output=True)
    # matrix_runner returns 2 only when hosq::parse rejects the input.
    if proc.returncode == 2:
        return None
    if proc.returncode == 0:
        return f"{target} accepted the input"
    detail = proc.stderr.decode("utf-8", errors="replace").strip()
    return f"{target} exited with {proc.returncode}, expected decode rejection (2): {detail}"


def main() -> int:
    if len(sys.argv) < 2:
        print("usage: check_matrix.py <matrix_runner_binary_or_directory> [cases.json]", file=sys.stderr)
        return 1

    runner_path = pathlib.Path(sys.argv[1]).resolve()
    runners = {fmt: str(runner_path / fmt if runner_path.is_dir() else runner_path) for fmt in FORMATS}
    root = pathlib.Path(__file__).resolve().parent
    cases_path = pathlib.Path(sys.argv[2]) if len(sys.argv) >= 3 else root / "matrix" / "cases.json"
    doc = json.loads(cases_path.read_text(encoding="utf-8"))
    cases = doc["cases"]

    # stats[suite][fmt] = [passed, skipped, failed]
    stats: dict[str, dict[str, list[int]]] = defaultdict(
        lambda: {fmt: [0, 0, 0] for fmt in FORMATS}
    )
    totals: dict[str, list[int]] = {fmt: [0, 0, 0] for fmt in FORMATS}
    failures: list[str] = []

    for case in cases:
        cid = case["id"]
        suite = case["suite"]
        schema = case["schema"]
        raw_data = case["data"]
        req = required_capabilities(schema, raw_data, is_root=True)
        expected = materialize_py(schema, raw_data)

        for fmt in FORMATS:
            missing = req - CODEC_PROFILES[fmt].capabilities()
            if missing:
                stats[suite][fmt][1] += 1
                totals[fmt][1] += 1
                continue

            try:
                encoded_in = ref_encode(fmt, expected)
            except Exception as exc:
                failures.append(f"[{fmt}] {cid}: reference encode failed: {exc}")
                stats[suite][fmt][2] += 1
                totals[fmt][2] += 1
                continue

            validation = subprocess.run(
                [runners[fmt], fmt, "__validate__"], input=encoded_in, capture_output=True
            )
            if validation.returncode:
                failures.append(f"[{fmt}] {cid}: wire validator rejected valid input: {validation.stderr!r}")
                stats[suite][fmt][2] += 1
                totals[fmt][2] += 1
                continue

            proc = subprocess.run(
                [runners[fmt], fmt, cid],
                input=encoded_in,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
            )
            if proc.returncode != 0:
                err_txt = proc.stderr.decode("utf-8", errors="replace").strip()
                failures.append(f"[{fmt}] {cid}: hosq runner failed (rc={proc.returncode}): {err_txt}")
                stats[suite][fmt][2] += 1
                totals[fmt][2] += 1
                continue

            try:
                decoded_out = ref_decode(fmt, proc.stdout)
            except Exception as exc:
                failures.append(f"[{fmt}] {cid}: reference decode of hosq output failed: {exc}")
                stats[suite][fmt][2] += 1
                totals[fmt][2] += 1
                continue

            diff = semantic_equal(expected, decoded_out)
            if diff is not None:
                failures.append(f"[{fmt}] {cid}: mismatch after Read->Write round-trip: {diff}")
                stats[suite][fmt][2] += 1
                totals[fmt][2] += 1
                continue

            stats[suite][fmt][0] += 1
            totals[fmt][0] += 1

    # Layer 2: Schema-level invalid cases (must be rejected by generated struct across all 7 formats)
    schema_inv_pass = {fmt: 0 for fmt in FORMATS}
    schema_inv_fail = {fmt: 0 for fmt in FORMATS}
    for inv in doc.get("schema_invalid_cases", []):
        iid = inv["id"]
        target = inv["target_case"]
        payload = inv["data"]
        for fmt in FORMATS:
            try:
                encoded_in = ref_encode(fmt, payload)
            except Exception as exc:
                failures.append(f"[{fmt}] {iid}: reference encode failed: {exc}")
                schema_inv_fail[fmt] += 1
                continue
            error = check_rejection(runners[fmt], fmt, target, encoded_in)
            if error is not None:
                failures.append(f"[{fmt}] {iid}: {error}")
                schema_inv_fail[fmt] += 1
            else:
                schema_inv_pass[fmt] += 1

    # Layer 3: Wire/syntax-level invalid cases (must be rejected by DOM-free __validate__)
    wire_inv_pass = {fmt: 0 for fmt in FORMATS}
    wire_inv_fail = {fmt: 0 for fmt in FORMATS}
    for inv in doc.get("wire_invalid_cases", []):
        iid = inv["id"]
        fmt = inv["format"]
        raw = bytes.fromhex(inv["hex"])
        error = check_rejection(runners[fmt], fmt, "__validate__", raw)
        if error is not None:
            failures.append(f"[{fmt}] {iid}: {error}")
            wire_inv_fail[fmt] += 1
        else:
            wire_inv_pass[fmt] += 1

    # Print Markdown matrix summary
    suites_ordered = list(dict.fromkeys(c["suite"] for c in cases))
    header = "| Suite | " + " | ".join(FORMATS) + " |"
    sep = "| --- | " + " | ".join("---" for _ in FORMATS) + " |"
    print(header)
    print(sep)
    for suite in suites_ordered:
        cells = []
        for fmt in FORMATS:
            p, s, f = stats[suite][fmt]
            cell = f"{p}/{p + f}"
            if s:
                cell += f" ({s} skip)"
            if f:
                cell += f" **{f} FAIL**"
            cells.append(cell)
        print(f"| {suite} | " + " | ".join(cells) + " |")
    total_cells = []
    for fmt in FORMATS:
        p, s, f = totals[fmt]
        cell = f"**{p}/{p + f}**"
        if s:
            cell += f" ({s} skip)"
        if f:
            cell += f" **{f} FAIL**"
        total_cells.append(cell)
    print("| **Valid Total** | " + " | ".join(total_cells) + " |")
    sinv_cells = [
        f"{schema_inv_pass[fmt]}/{schema_inv_pass[fmt] + schema_inv_fail[fmt]}"
        + (f" **{schema_inv_fail[fmt]} FAIL**" if schema_inv_fail[fmt] else "")
        for fmt in FORMATS
    ]
    print("| **Schema Invalid** | " + " | ".join(sinv_cells) + " |")
    winv_cells = [
        f"{wire_inv_pass[fmt]}/{wire_inv_pass[fmt] + wire_inv_fail[fmt]}"
        + (f" **{wire_inv_fail[fmt]} FAIL**" if wire_inv_fail[fmt] else "")
        for fmt in FORMATS
    ]
    print("| **Wire Invalid** | " + " | ".join(winv_cells) + " |")

    if failures:
        print("\nFailures:", file=sys.stderr)
        for line in failures:
            print("  -", line, file=sys.stderr)
        return 1

    total_passed = sum(totals[fmt][0] for fmt in FORMATS)
    total_skipped = sum(totals[fmt][1] for fmt in FORMATS)
    total_sinv = sum(schema_inv_pass.values())
    total_winv = sum(wire_inv_pass.values())
    print(
        f"\nMatrix OK: {total_passed} valid Read->Write round-trips passed "
        f"({total_skipped} spec-skipped), {total_sinv} schema-invalid rejected, "
        f"{total_winv} wire-invalid rejected, 0 failed."
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
