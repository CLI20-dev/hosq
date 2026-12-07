"""Reference codecs and representability rules for the conformance matrix."""

from __future__ import annotations

import io
import json
import math
import re
import tomllib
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
        stream = io.BytesIO(raw)
        value = cbor2.load(stream, read_size=1)
        if stream.read(1):
            raise ValueError("trailing bytes after CBOR document")
        return value
    if fmt == "flexbuffers":
        return flexbuffers.Loads(raw)
    if fmt == "yaml":
        return yaml.safe_load(raw.decode("utf-8"))
    raise ValueError(f"Unknown format: {fmt}")
