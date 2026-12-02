#!/usr/bin/env python3
"""Generate C++ schema structs and round-trip runner from conformance/matrix/cases.json."""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import shutil
import subprocess
from typing import Any


PRIMITIVE_FIELD_MAP = {
    "string": "t::String",
    "int64": "t::Int64",
    "uint64": "t::Uint64",
    "float64": "t::Float64",
    "bool": "t::Bool",
    "null": "t::Null",
    "bytes": "t::Bytes",
}

PRIMITIVE_VALUE_MAP = {
    "string": "v::String",
    "int64": "v::Int64",
    "uint64": "v::Uint64",
    "float64": "v::Float64",
    "bool": "v::Bool",
    "null": "v::Null",
    "bytes": "v::Bytes",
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
            return f"v::Array<{elem_ty}>"
        if kind == "tuple":
            sname = self.emit_tuple_struct(schema, prefix)
            return f"Elem<scan::array | decode::to<{sname}> | store::assign, encode::value>"
        if kind == "mapping":
            k_ty = self.value_type_for(schema["key"], f"{prefix}_Key")
            v_ty = self.value_type_for(schema["value"], f"{prefix}_Val")
            return f"v::Mapping<{k_ty}, {v_ty}>"
        if kind == "object":
            sname = self.emit_object_struct(schema, prefix)
            return f"Elem<scan::object | decode::to<{sname}> | store::assign, encode::value>"
        raise ValueError(f"Unsupported schema type: {kind}")

    def field_decl_for(
        self, field: dict[str, Any], prefix: str, idx: int
    ) -> str:
        key_lit = cpp_str_literal(field["key"])
        schema = field["schema"]
        kind = schema["type"]
        member_name = sanitize_ident(field["key"], idx)

        opts: list[str] = ["t::allow_missing"]
        aliases = field.get("aliases", [])
        if aliases:
            alias_args = ", ".join(cpp_str_literal(a) for a in aliases)
            opts.append(f"t::alias<{alias_args}>")
        opt_suffix = ", " + ", ".join(opts)

        if kind in PRIMITIVE_FIELD_MAP:
            return f"  {PRIMITIVE_FIELD_MAP[kind]}<{key_lit}{opt_suffix}> {member_name};"
        if kind == "array":
            elem_ty = self.value_type_for(schema["elem"], f"{prefix}_{member_name}_Elem")
            return f"  t::Array<{key_lit}, {elem_ty}{opt_suffix}> {member_name};"
        if kind == "tuple":
            sname = self.emit_tuple_struct(schema, f"{prefix}_{member_name}")
            return (
                f"  t::Field<{key_lit}, "
                f"Elem<scan::array | decode::to<{sname}> | store::assign, encode::value>"
                f"{opt_suffix}> {member_name};"
            )
        if kind == "mapping":
            k_ty = self.value_type_for(schema["key"], f"{prefix}_{member_name}_Key")
            v_ty = self.value_type_for(schema["value"], f"{prefix}_{member_name}_Val")
            return f"  t::Mapping<{key_lit}, {k_ty}, {v_ty}{opt_suffix}> {member_name};"
        if kind == "object":
            sname = self.emit_object_struct(schema, f"{prefix}_{member_name}")
            return (
                f"  t::Field<{key_lit}, "
                f"Elem<scan::object | decode::to<{sname}> | store::assign, encode::value>"
                f"{opt_suffix}> {member_name};"
            )
        raise ValueError(f"Unsupported field schema type: {kind}")

    def emit_tuple_struct(self, schema: dict[str, Any], prefix: str) -> str:
        sname = self.next_struct_name(prefix)
        lines = [f"struct {sname} {{"]
        for idx, elem in enumerate(schema["elems"]):
            elem_ty = self.value_type_for(elem, f"{sname}_E{idx}")
            lines.append(f"  {elem_ty} e_{idx};")
        lines.append("};")
        self.struct_defs.append("\n".join(lines))
        return sname

    def emit_object_struct(self, schema: dict[str, Any], prefix: str) -> str:
        sname = self.next_struct_name(prefix)
        lines = [f"struct {sname} {{"]
        for idx, field in enumerate(schema["fields"]):
            lines.append(self.field_decl_for(field, sname, idx))
        lines.append("};")
        self.struct_defs.append("\n".join(lines))
        return sname

    def root_type_for(self, case_id: str, schema: dict[str, Any]) -> str:
        pascal = "".join(part.capitalize() for part in case_id.split("_"))
        prefix = f"Case_{pascal}"
        if schema["type"] == "object":
            return self.emit_object_struct(schema, prefix)
        return self.value_type_for(schema, prefix)


def format_dispatch() -> list[str]:
    # A standalone build supports every codec. CI builds one executable per
    # format to bound the number of template instantiations in each compiler.
    lines = []
    for fmt in ("json", "toml", "msgpack", "bson", "cbor", "flexbuffers", "yaml"):
        reader = "FastReader" if fmt == "json" else "Reader"
        writer = "CompactWriter" if fmt == "json" else "Writer"
        lines.extend([
            "#ifdef HOSQ_MATRIX_FORMAT",
            f'  if constexpr (std::string_view(HOSQ_MATRIX_FORMAT) == "{fmt}")',
            "#endif",
            f'  if (fmt == "{fmt}")',
            f"    return run_roundtrip<{fmt}::{reader}<>, {fmt}::{writer}<>, Schema>(input);",
        ])
    return lines


def generate(cases_path: pathlib.Path, out_path: pathlib.Path) -> None:
    doc = json.loads(cases_path.read_text(encoding="utf-8"))
    cases = doc["cases"]

    cg = CodeGen()
    case_types: list[tuple[str, str]] = []
    for case in cases:
        root_ty = cg.root_type_for(case["id"], case["schema"])
        case_types.append((case["id"], root_ty))

    lines: list[str] = [
        "// AUTO-GENERATED by conformance/gen_matrix.py from conformance/matrix/cases.json.",
        "// Do not edit by hand; run `python3 conformance/gen_matrix.py` to regenerate.",
        "",
        "#include <cstdint>",
        "#include <iostream>",
        "#include <iterator>",
        "#include <string>",
        "#include <string_view>",
        "#include <tuple>",
        "",
        '#include "hosq/bson/reader.hh"',
        '#include "hosq/bson/writer.hh"',
        '#include "hosq/cbor/reader.hh"',
        '#include "hosq/cbor/writer.hh"',
        '#include "hosq/flexbuffers/reader.hh"',
        '#include "hosq/flexbuffers/writer.hh"',
        '#include "hosq/hosq.hh"',
        '#include "hosq/json/compact_writer.hh"',
        '#include "hosq/json/fast_reader.hh"',
        '#include "hosq/json/detail/validated_value.hh"',
        '#include "hosq/msgpack/reader.hh"',
        '#include "hosq/msgpack/writer.hh"',
        '#include "hosq/toml/reader.hh"',
        '#include "hosq/toml/writer.hh"',
        '#include "hosq/yaml/reader.hh"',
        '#include "hosq/yaml/writer.hh"',
        "",
        "namespace {",
        "using namespace hosq;",
        "namespace t = hosq::types;",
        "namespace v = hosq::types::value;",
        "",
        "template <class Reader, class Writer, class Schema>",
        "auto run_roundtrip(std::string_view input) -> int {",
        "  Schema doc{};",
        "  const auto err = hosq::parse<Reader>(doc, input);",
        "  if (err) {",
        '    std::cerr << "decode error: " << err.detail << " (offset=" << err.offset << ")\\n";',
        "    return 2;",
        "  }",
        "  std::string out;",
        "  Writer writer(out);",
        "  if (!hosq::encode_into(doc, writer)) {",
        '    std::cerr << "encode error: " << writer.error().detail << "\\n";',
        "    return 3;",
        "  }",
        "  std::cout.write(out.data(), static_cast<std::streamsize>(out.size()));",
        "  return 0;",
        "}",
        "",
        "template <class Reader>",
        "auto run_validate(std::string_view input) -> int {",
        "  Reader reader;",
        "  typename Reader::state_type state{};",
        "  reader.reset(state, input);",
        "  if (reader.next_token(state)) {",
        "    if constexpr (std::same_as<Reader, json::FastReader<>>) {",
        "      if (json::detail::validate_value<false>(reader, state, [](auto&, auto) {}))",
        "        (void)reader.next_token(state);",
        "    } else {",
        "      while (reader.current_token(state).type != TokenType::End && reader.next_token(state)) {}",
        "    }",
        "    if (!reader.error(state) && reader.current_token(state).type == TokenType::End) return 0;",
        "  }",
        "  const auto err = reader.error(state);",
        "  if (err) {",
        '    std::cerr << "validate error: " << err.detail << " (offset=" << err.offset << ")\\n";',
        "  }",
        "  return 2;",
        "}",
        "",
        "auto dispatch_validate(std::string_view fmt, std::string_view input) -> int {",
        '  if (fmt == "json") return run_validate<json::FastReader<>>(input);',
        '  if (fmt == "toml") return run_validate<toml::Reader<>>(input);',
        '  if (fmt == "msgpack") return run_validate<msgpack::Reader<>>(input);',
        '  if (fmt == "bson") return run_validate<bson::Reader<>>(input);',
        '  if (fmt == "cbor") return run_validate<cbor::Reader<>>(input);',
        '  if (fmt == "flexbuffers") return run_validate<flexbuffers::Reader<>>(input);',
        '  if (fmt == "yaml") return run_validate<yaml::Reader<>>(input);',
        '  std::cerr << "unknown format: " << fmt << "\\n";',
        "  return 1;",
        "}",
        "",
        "template <class Schema>",
        "auto dispatch_format(std::string_view fmt, std::string_view input) -> int {",
        *format_dispatch(),
        '  std::cerr << "unknown format: " << fmt << "\\n";',
        "  return 1;",
        "}",
        "",
    ]

    for sdef in cg.struct_defs:
        lines.append(sdef)
        lines.append("")

    lines.extend(
        [
            "}  // namespace",
            "",
            "auto main(int argc, char** argv) -> int {",
            "  if (argc != 3) {",
            '    std::cerr << "usage: matrix_runner <format> <case_id>\\n";',
            "    return 1;",
            "  }",
            "  const std::string_view fmt(argv[1]);",
            "  const std::string_view case_id(argv[2]);",
            "  const std::string input{std::istreambuf_iterator<char>(std::cin),",
            "                          std::istreambuf_iterator<char>()};",
            '  if (case_id == "__validate__") return dispatch_validate(fmt, input);',
        ]
    )

    for cid, root_ty in case_types:
        lines.append(
            f'  if (case_id == "{cid}") return dispatch_format<{root_ty}>(fmt, input);'
        )

    lines.extend(
        [
            '  std::cerr << "unknown case_id: " << case_id << "\\n";',
            "  return 1;",
            "}",
            "",
        ]
    )

    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text("\n".join(lines), encoding="utf-8")

    clang_format = shutil.which("clang-format")
    if clang_format:
        style = pathlib.Path(__file__).resolve().parents[1] / ".clang-format"
        subprocess.run([clang_format, f"--style=file:{style}", "-i", str(out_path)], check=True)


def main() -> int:
    root = pathlib.Path(__file__).resolve().parent
    cases_path = root / "matrix" / "cases.json"
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=pathlib.Path, default=root / "matrix" / "matrix_runner.cpp")
    out_path = parser.parse_args().output
    generate(cases_path, out_path)
    print(f"Generated {out_path} from {cases_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
