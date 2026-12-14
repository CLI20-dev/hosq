#!/usr/bin/env python3
"""Generate the per-case C++ headers, expected values, and wire inputs."""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import shutil
import subprocess
import tempfile
from typing import Any

from import_corpora import collect_cases
from matrix_cases import MATRIX_DIR
from matrix_codecs import CODEC_PROFILES, FORMATS, materialize_py, ref_encode, required_capabilities


PRIMITIVE_VALUE_MAP = {
    "string": "t::String",
    "int64": "t::Int64",
    "uint64": "t::Uint64",
    "float64": "t::Float64",
    "bool": "t::Bool",
    "null": "t::Null",
    "bytes": "t::Bytes",
}


def cpp_str_literal(s: str) -> str:
    """Encode a Python str as a valid C++ UTF-8 string literal."""
    raw = s.encode("utf-8")
    out = ['"']
    for b in raw:
        if b == ord("\\"):
            out.append("\\\\")
        elif b == ord('"'):
            out.append('\\"')
        elif b == ord("\n"):
            out.append("\\n")
        elif b == ord("\r"):
            out.append("\\r")
        elif b == ord("\t"):
            out.append("\\t")
        elif 0x20 <= b <= 0x7E:
            out.append(chr(b))
        else:
            out.append(f"\\{b:03o}")
    out.append('"')
    return "".join(out)


def sanitize_ident(name: str, index: int) -> str:
    cleaned = re.sub(r"[^a-zA-Z0-9_]", "_", name)
    if not cleaned or cleaned[0].isdigit():
        cleaned = f"f_{cleaned}"
    return f"{cleaned}_{index}"


class CodeGen:
    def __init__(self) -> None:
        self.struct_defs: list[str] = []
        self.counter = 0

    def next_struct_name(self, prefix: str) -> str:
        self.counter += 1
        return f"{prefix}_{self.counter}"

    def value_type_for(self, schema: dict[str, Any], prefix: str) -> str:
        kind = schema["type"]
        if kind in PRIMITIVE_VALUE_MAP:
            return PRIMITIVE_VALUE_MAP[kind]
        if kind == "array":
            elem_ty = self.value_type_for(schema["elem"], f"{prefix}_Elem")
            return f"t::Array<{elem_ty}>"
        if kind == "tuple":
            sname = self.emit_tuple_struct(schema, prefix)
            return f"Elem<scan::array | decode::to<{sname}> | store::assign, encode::value>"
        if kind == "mapping":
            k_ty = self.value_type_for(schema["key"], f"{prefix}_Key")
            v_ty = self.value_type_for(schema["value"], f"{prefix}_Val")
            return f"t::Mapping<{k_ty}, {v_ty}>"
        if kind == "object":
            sname = self.emit_object_struct(schema, prefix)
            return f"Elem<scan::object | decode::to<{sname}> | store::assign, encode::value>"
        raise ValueError(f"Unsupported schema type: {kind}")

    def field_decl_for(
        self, field: dict[str, Any], prefix: str, idx: int
    ) -> str:
        key_lit = cpp_str_literal(field["key"])
        schema = field["schema"]
        member_name = sanitize_ident(field["key"], idx)

        aliases = field.get("aliases", [])
        opt_suffix = ""
        if aliases:
            alias_args = ", ".join(cpp_str_literal(a) for a in aliases)
            opt_suffix = f", t::alias<{alias_args}>"

        value = self.value_type_for(schema, f"{prefix}_{member_name}")
        policy = field.get("presence", "optional")
        wrapper = {"required": "Field", "optional": "Optional", "default": "Default"}[policy]
        initializer = ""
        if policy == "default":
            default = field["default"]
            if schema["type"] == "string":
                # The explicit length preserves embedded NULs.
                literal = cpp_str_literal(default)
                if "\0" in default:
                    literal = f"std::string{{{literal}, {len(default.encode('utf-8'))}}}"
            elif schema["type"] in ("bool", "int64", "uint64", "float64"):
                literal = json.dumps(default, allow_nan=False)
                if schema["type"] == "uint64":
                    literal += "ULL"
            else:
                raise ValueError(f"unsupported default for {schema['type']}")
            initializer = "{" + literal + "}"
        return f"  hosq::{wrapper}<{key_lit}, {value}{opt_suffix}> {member_name}{initializer};"

    def emit_tuple_struct(self, schema: dict[str, Any], prefix: str) -> str:
        sname = self.next_struct_name(prefix)
        lines = [f"struct {sname} {{"]
        for idx, elem in enumerate(schema["elems"]):
            elem_ty = self.value_type_for(elem, f"{sname}_E{idx}")
            lines.append(f"  {elem_ty} e_{idx};")
        lines.append("};")
        self.struct_defs.append("\n".join(lines))
        return sname

    def emit_object_struct(self, schema: dict[str, Any], prefix: str, *, root: bool = False) -> str:
        sname = prefix if root else self.next_struct_name(prefix)
        lines = [f"struct {sname} {{"]
        for idx, field in enumerate(schema["fields"]):
            lines.append(self.field_decl_for(field, sname, idx))
        lines.append("};")
        self.struct_defs.append("\n".join(lines))
        return sname

    def root_type_for(self, schema: dict[str, Any]) -> str:
        if schema["type"] == "object":
            return self.emit_object_struct(schema, "Schema", root=True)
        return self.value_type_for(schema, "Value")


def write_case(root: pathlib.Path, kind: str, case: dict) -> None:
    cid = case["id"]
    folder = root / cid
    folder.mkdir()
    headers = ["#pragma once", ""]
    if kind == "valid":
        cg = CodeGen()
        schema = case["schema"]
        root_type = cg.root_type_for(schema)
        headers.extend(['#include "hosq/hosq.hh"', "", f"namespace matrix_cases::{cid} {{",
                        "using namespace hosq;", "namespace t = hosq::types;", ""])
        headers.extend(cg.struct_defs)
        if root_type != "Schema":
            headers.append(f"using Schema = {root_type};")
        required = required_capabilities(schema, case["data"])
        value = materialize_py(schema, case["data"])
        inputs = {fmt: ref_encode(fmt, value) for fmt in FORMATS
                  if required <= CODEC_PROFILES[fmt].capabilities()}
    elif kind == "schema-invalid":
        target = case["target_case"]
        headers.extend([f'#include "../{target}/case.hh"', "", f"namespace matrix_cases::{cid} {{",
                        f"using Schema = matrix_cases::{target}::Schema;"])
        inputs = {fmt: ref_encode(fmt, case["data"]) for fmt in FORMATS}
    else:
        fmt = case["format"]
        reader = "FastReader" if fmt == "json" else "Reader"
        headers.extend([f'#include "hosq/format/{fmt}/reader.hh"', "", f"namespace matrix_cases::{cid} {{",
                        f"using Reader = hosq::{fmt}::{reader}<>;"])
        inputs = {fmt: case["wire_bytes"]}
    headers.append(f"}}  // namespace matrix_cases::{cid}")
    (folder / "case.hh").write_text("\n".join(headers) + "\n", encoding="utf-8")
    metadata = {"kind": kind, **case}
    metadata.pop("wire_bytes", None)
    (folder / "case.json").write_text(json.dumps(metadata, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    for fmt, payload in inputs.items():
        (folder / f"input.{fmt}").write_bytes(payload)


def generate(root: pathlib.Path) -> None:
    groups = collect_cases()
    valid = {case["id"] for case in groups["valid"]}
    registry = {}
    for kind, cases in groups.items():
        for case in cases:
            cid = case["id"]
            if not re.fullmatch(r"[a-z][a-z0-9_]*", cid) or cid in registry:
                raise ValueError(f"invalid or duplicate case ID: {cid}")
            if kind == "schema-invalid" and case["target_case"] not in valid:
                raise ValueError(f"{cid}: unknown schema {case['target_case']}")
            write_case(root, kind, case)
            registry[cid] = kind

    ids = sorted(registry)
    lines = ["#pragma once", "", "#include <iostream>", "#include <string_view>", ""]
    lines.extend(f'#include "{cid}/case.hh"' for cid in ids)
    lines.extend(["", "namespace matrix_cases {", "", "template <class Typed, class Wire>",
                  "auto visit(std::string_view id, Typed typed, Wire wire) -> int {"])
    for cid in ids:
        call = (f"wire.template operator()<{cid}::Reader>()" if registry[cid] == "wire-invalid"
                else f"typed.template operator()<{cid}::Schema>()")
        lines.append(f'  if (id == "{cid}") return {call};')
    lines.extend(['  std::cerr << "unknown case_id: " << id << "\\n";', "  return 1;", "}",
                  "", "}  // namespace matrix_cases", ""])
    (root / "cases.hh").write_text("\n".join(lines), encoding="utf-8")
    style = MATRIX_DIR.parents[1] / ".clang-format"
    subprocess.run(["clang-format", f"--style=file:{style}", "-i", *sorted(root.rglob("*.hh"))], check=True)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output-dir", type=pathlib.Path, default=MATRIX_DIR / "generated")
    output = parser.parse_args().output_dir
    with tempfile.TemporaryDirectory() as tmp:
        fresh = pathlib.Path(tmp)
        generate(fresh)
        # Remove retired cases and formats only after every case generated successfully.
        for metadata in output.glob("*/case.json"):
            for old in [metadata, metadata.with_suffix(".hh"), *metadata.parent.glob("input.*")]:
                if not (fresh / old.relative_to(output)).exists():
                    old.unlink(missing_ok=True)
            if not any(metadata.parent.iterdir()):
                metadata.parent.rmdir()
        shutil.copytree(fresh, output, dirs_exist_ok=True)
    print(f"Generated matrix in {output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
