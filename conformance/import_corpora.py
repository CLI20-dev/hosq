#!/usr/bin/env python3
"""Refresh the suite imports and wire-invalid fixtures from the pinned corpora."""

from __future__ import annotations

import hashlib
import json
import math
import os
import pathlib
import re
import tomllib
from typing import Any

import bson
import cbor2
import msgpack
import yaml

from check_flexbuffers import google_fixtures
from matrix_cases import MATRIX_DIR, read_case

I64_MIN = -(1 << 63)
I64_MAX = (1 << 63) - 1
U64_MAX = (1 << 64) - 1


def sanitize_id(s: str) -> str:
    s = re.sub(r"[^a-zA-Z0-9]+", "_", s).strip("_").lower()
    if not s or s[0].isdigit():
        s = "c_" + s
    return s[:64]


def infer_schema_and_data(value: Any, depth: int = 0) -> tuple[dict[str, Any], Any] | None:
    """Infer a 1:1 hosq::types schema and canonical JSON data from a Python value."""
    if depth > 6:
        return None
    if value is None:
        return {"type": "null"}, None
    if isinstance(value, bool):
        return {"type": "bool"}, value
    if isinstance(value, int):
        if I64_MIN <= value <= I64_MAX:
            return {"type": "int64"}, int(value)
        if 0 <= value <= U64_MAX:
            return {"type": "uint64"}, int(value)
        return None  # bignum > 64-bit
    if isinstance(value, float):
        if math.isnan(value):
            return None  # NaN != NaN requires special handling; skip auto-import
        if math.isinf(value):
            return {"type": "float64"}, {"$float": "inf" if value > 0 else "-inf"}
        return {"type": "float64"}, value
    if isinstance(value, (bytes, bytearray)):
        if len(value) > 256:
            return None
        return {"type": "bytes"}, {"$bytes": bytes(value).hex()}
    if isinstance(value, str):
        if len(value) > 512:
            return None
        # Reject lone surrogates (invalid UTF-8)
        try:
            value.encode("utf-8", errors="strict")
        except UnicodeEncodeError:
            return None
        return {"type": "string"}, value
    if isinstance(value, list):
        if len(value) > 24:
            return None
        if not value:
            return {"type": "array", "elem": {"type": "int64"}}, []
        inferred = [infer_schema_and_data(x, depth + 1) for x in value]
        if any(r is None for r in inferred):
            return None
        schemas = [r[0] for r in inferred]  # type: ignore[index]
        datas = [r[1] for r in inferred]    # type: ignore[index]
        first_s = schemas[0]
        if all(s == first_s for s in schemas):
            return {"type": "array", "elem": first_s}, datas
        # Heterogeneous list -> std::tuple (only if <= 8 elements to keep compile fast)
        if len(schemas) <= 8:
            return {"type": "tuple", "elems": schemas}, datas
        return None
    if isinstance(value, dict):
        if len(value) > 16:
            return None
        if not value:
            return {
                "type": "mapping",
                "key": {"type": "string"},
                "value": {"type": "int64"},
            }, {}
        if all(isinstance(k, str) for k in value.keys()):
            fields = []
            out_obj: dict[str, Any] = {}
            for k, v in value.items():
                try:
                    k.encode("utf-8", errors="strict")
                except UnicodeEncodeError:
                    return None
                if "\x00" in k or len(k) > 64:
                    return None
                res = infer_schema_and_data(v, depth + 1)
                if res is None:
                    return None
                f_schema, f_data = res
                fields.append({"key": k, "schema": f_schema})
                out_obj[k] = f_data
            return {"type": "object", "fields": fields}, out_obj
        # Non-string keyed map (e.g. int64 -> T)
        k_inferred = [infer_schema_and_data(k, depth + 1) for k in value.keys()]
        v_inferred = [infer_schema_and_data(v, depth + 1) for v in value.values()]
        if any(r is None for r in k_inferred) or any(r is None for r in v_inferred):
            return None
        k_schemas = [r[0] for r in k_inferred]  # type: ignore[index]
        v_schemas = [r[0] for r in v_inferred]  # type: ignore[index]
        if (
            k_schemas[0]["type"] in ("int64", "uint64", "string")
            and all(s == k_schemas[0] for s in k_schemas)
            and all(s == v_schemas[0] for s in v_schemas)
        ):
            pairs = [
                [k_inferred[i][1], v_inferred[i][1]]  # type: ignore[index]
                for i in range(len(value))
            ]
            return {
                "type": "mapping",
                "key": k_schemas[0],
                "value": v_schemas[0],
            }, pairs
        return None
    return None


def schema_signature(schema: dict[str, Any]) -> str:
    kind = schema["type"]
    if kind == "array":
        return f"arr({schema_signature(schema['elem'])})"
    if kind == "tuple":
        return "tup(" + ",".join(schema_signature(e) for e in schema["elems"]) + ")"
    if kind == "mapping":
        return f"map({schema_signature(schema['key'])},{schema_signature(schema['value'])})"
    if kind == "object":
        return "obj(" + ",".join(sorted(schema_signature(f["schema"]) for f in schema["fields"])) + ")"
    return kind


def import_json_suite(repo_dir: pathlib.Path) -> list[dict[str, Any]]:
    valid_cases: list[dict[str, Any]] = []
    seen_sigs: set[str] = set()
    test_dir = repo_dir / "test_parsing"
    for p in sorted(test_dir.glob("y_*.json")):
        try:
            val = json.loads(p.read_bytes().decode("utf-8"))
        except Exception:
            continue
        res = infer_schema_and_data(val)
        if res is None:
            continue
        schema, data = res
        sig = schema_signature(schema)
        if sig in seen_sigs:
            continue
        seen_sigs.add(sig)
        valid_cases.append(
            {
                "id": sanitize_id(f"imp_json_{p.stem}"),
                "suite": "json-suite",
                "source_file": f"test_parsing/{p.name}",
                "description": f"Imported from nst/JSONTestSuite ({p.name})",
                "schema": schema,
                "data": data,
            }
        )
    return valid_cases


def import_toml_suite(repo_dir: pathlib.Path) -> list[dict[str, Any]]:
    valid_cases: list[dict[str, Any]] = []
    seen_sigs: set[str] = set()
    tests = repo_dir / "tests"
    manifest = (tests / "files-toml-1.0.0").read_text().splitlines()
    for name in sorted(n for n in manifest if n.startswith("valid/") and n.endswith(".toml")):
        p = tests / name
        try:
            val = tomllib.loads(p.read_bytes().decode("utf-8"))
        except Exception:
            continue
        res = infer_schema_and_data(val)
        if res is None:
            continue
        schema, data = res
        sig = schema_signature(schema)
        if sig in seen_sigs:
            continue
        seen_sigs.add(sig)
        rel = p.relative_to(repo_dir).as_posix()
        valid_cases.append(
            {
                "id": sanitize_id(f"imp_toml_{p.parent.name}_{p.stem}"),
                "suite": "toml-suite",
                "source_file": rel,
                "description": f"Imported from toml-lang/toml-test ({rel})",
                "schema": schema,
                "data": data,
            }
        )
    return valid_cases


def import_cbor_suite(repo_dir: pathlib.Path) -> list[dict[str, Any]]:
    valid_cases: list[dict[str, Any]] = []
    seen_sigs: set[str] = set()
    vec_file = repo_dir / "appendix_a.json"
    entries = json.loads(vec_file.read_text(encoding="utf-8"))
    for idx, entry in enumerate(entries):
        try:
            raw = bytes.fromhex(entry["hex"])
            val = cbor2.loads(raw)
        except Exception:
            continue
        # Only import structured containers or interesting uint64/bytes
        if not isinstance(val, (dict, list, bytes)):
            continue
        res = infer_schema_and_data(val)
        if res is None:
            continue
        schema, data = res
        sig = schema_signature(schema)
        if sig in seen_sigs:
            continue
        seen_sigs.add(sig)
        valid_cases.append(
            {
                "id": f"imp_cbor_vec_{idx}",
                "suite": "cbor-suite",
                "source_file": f"appendix_a.json[{idx}]",
                "description": f"Imported from cbor/test-vectors appendix_a.json[{idx}]",
                "schema": schema,
                "data": data,
            }
        )
    return valid_cases


def import_msgpack_suite(repo_dir: pathlib.Path) -> list[dict[str, Any]]:
    valid_cases: list[dict[str, Any]] = []
    seen_sigs: set[str] = set()
    src_dir = repo_dir / "src"
    for p in sorted(src_dir.glob("*.yaml")):
        try:
            entries = yaml.safe_load(p.read_text(encoding="utf-8"))
        except Exception:
            continue
        if not isinstance(entries, list):
            continue
        for idx, entry in enumerate(entries):
            if not isinstance(entry, dict) or "msgpack" not in entry:
                continue
            hex_list = entry["msgpack"]
            if not hex_list:
                continue
            try:
                raw = bytes.fromhex(hex_list[0].replace("-", ""))
                val = msgpack.unpackb(raw, strict_map_key=False)
            except Exception:
                continue
            if not isinstance(val, (dict, list, bytes)):
                continue
            res = infer_schema_and_data(val)
            if res is None:
                continue
            schema, data = res
            sig = schema_signature(schema)
            if sig in seen_sigs:
                continue
            seen_sigs.add(sig)
            valid_cases.append(
                {
                    "id": sanitize_id(f"imp_msgpack_{p.stem}_{idx}"),
                    "suite": "msgpack-suite",
                    "source_file": f"src/{p.name}[{idx}]",
                    "description": f"Imported from kawanet/msgpack-test-suite ({p.name}[{idx}])",
                    "schema": schema,
                    "data": data,
                }
            )
    return valid_cases


def import_bson_suite(repo_dir: pathlib.Path) -> list[dict[str, Any]]:
    valid_cases: list[dict[str, Any]] = []
    seen_sigs: set[str] = set()
    test_dir = repo_dir / "source" / "bson-corpus" / "tests"
    # Types with a portable value model for the cross-format matrix.
    # check_bson.py separately reads every BSON corpus file, including BSON-specific types.
    target_files = ["document.json", "array.json", "boolean.json", "int64.json", "double.json", "string.json", "null.json", "binary.json"]
    for fname in target_files:
        p = test_dir / fname
        if not p.exists():
            continue
        doc = json.loads(p.read_text(encoding="utf-8"))
        for idx, v in enumerate(doc.get("valid", [])):
            cbson = v.get("canonical_bson")
            if not cbson:
                continue
            try:
                val = bson.decode(bytes.fromhex(cbson))
            except Exception:
                continue
            res = infer_schema_and_data(val)
            if res is None:
                continue
            schema, data = res
            sig = schema_signature(schema)
            if sig in seen_sigs:
                continue
            seen_sigs.add(sig)
            valid_cases.append(
                {
                    "id": sanitize_id(f"imp_bson_{p.stem}_{idx}"),
                    "suite": "bson-suite",
                    "source_file": f"source/bson-corpus/tests/{fname}[valid:{idx}]",
                    "description": f"Imported from mongodb/specifications ({fname}: {v.get('description', '')})",
                    "schema": schema,
                    "data": data,
                }
            )
    return valid_cases


def import_yaml_suite(repo_dir: pathlib.Path) -> list[dict[str, Any]]:
    valid_cases: list[dict[str, Any]] = []
    seen_sigs: set[str] = set()
    for source in sorted(repo_dir.rglob("in.yaml")):
        case_dir = source.parent
        if (case_dir / "error").exists():
            continue
        in_json = case_dir / "in.json"
        if not in_json.exists():
            continue
        try:
            val = json.loads(in_json.read_text(encoding="utf-8"))
        except Exception:
            continue
        if not isinstance(val, (dict, list)):
            continue
        res = infer_schema_and_data(val)
        if res is None:
            continue
        schema, data = res
        sig = schema_signature(schema)
        if sig in seen_sigs:
            continue
        seen_sigs.add(sig)
        case_name = case_dir.relative_to(repo_dir).as_posix()
        valid_cases.append(
            {
                "id": sanitize_id(f"imp_yaml_{case_name}"),
                "suite": "yaml-suite",
                "source_file": f"{case_name}/in.json",
                "description": f"Imported from yaml/yaml-test-suite ({case_name})",
                "schema": schema,
                "data": data,
            }
        )
    return valid_cases


def import_flexbuffers_suite(repo_dir: pathlib.Path) -> list[dict[str, Any]]:
    fixtures, _, upstream = google_fixtures(repo_dir)
    values = [
        (name.lower(), name, list(getattr(upstream, name)))
        for name in ("INT_MIN_MAX_VALUES", "UINT_MIN_MAX_VALUES")
    ]
    for wire, (name, value) in fixtures.items():
        digest = hashlib.sha256(wire).hexdigest()[:12]
        values.append((digest, name, value))

    cases = []
    seen = set()
    for ident, source, value in values:
        inferred = infer_schema_and_data(value)
        if inferred is None:
            continue
        schema, data = inferred
        signature = schema_signature(schema)
        if signature in seen:
            continue
        seen.add(signature)
        cases.append({
            "id": f"imp_flexbuffers_{ident}",
            "suite": "flexbuffers-suite",
            "source_file": f"tests/py_flexbuffers_test.py::{source}",
            "description": f"Imported from google/flatbuffers ({source})",
            "schema": schema,
            "data": data,
        })
    return cases


def collect_cases() -> dict:
    inputs = MATRIX_DIR / "cases"
    valid = [read_case(path) for path in sorted((inputs / "valid").glob("*.json"))]
    wire_invalid = []
    sources = {}
    for fmt, env, importer in (
        ("json", "HOSQ_JSON_CORPUS", import_json_suite),
        ("toml", "HOSQ_TOML_CORPUS", import_toml_suite),
        ("cbor", "HOSQ_CBOR_CORPUS", import_cbor_suite),
        ("msgpack", "HOSQ_MSGPACK_CORPUS", import_msgpack_suite),
        ("bson", "HOSQ_BSON_CORPUS", import_bson_suite),
        ("yaml", "HOSQ_YAML_CORPUS", import_yaml_suite),
        ("flexbuffers", "HOSQ_FLATBUFFERS_CORPUS", import_flexbuffers_suite),
    ):
        sources[fmt] = pathlib.Path(os.environ[env])
        cases = importer(sources[fmt])
        valid.extend(cases)
        print(f"{fmt}: imported {len(cases)} valid cases")

    for path in sorted((inputs / "wire-invalid").glob("*/*")):
        fmt = path.parent.name
        if path.name.endswith(".source.json"):
            case = read_case(path, ".source.json")
            if case["format"] != fmt:
                raise ValueError(f"{path}: case format must match its directory")
            source = case["source_file"]
            if fmt == "bson":
                filename, index = source.removesuffix("]").split("[decodeErrors:")
                group = json.loads((sources[fmt] / filename).read_text())
                raw = bytes.fromhex(group["decodeErrors"][int(index)]["bson"])
            else:
                raw = (sources[fmt] / source).read_bytes()
        else:
            if path.suffix != f".{fmt}" or fmt not in sources:
                raise ValueError(f"{path}: expected a .{fmt} wire input")
            case = {"id": path.stem, "format": fmt, "source_file": "handcrafted"}
            raw = path.read_bytes()
        case["wire_bytes"] = raw
        wire_invalid.append(case)
    return {
        "valid": valid,
        "schema-invalid": [read_case(path) for path in sorted((inputs / "schema-invalid").glob("*.json"))],
        "wire-invalid": wire_invalid,
    }
