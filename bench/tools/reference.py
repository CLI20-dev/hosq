"""Render complete, human-readable copies outside the benchmark input tree."""

import argparse
import hashlib
import json
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "studies"))
from json_dom.irregular_tree import tree

BENCH = Path(__file__).resolve().parents[1]
TWITTER_SHA = "30721e496a8d73cfc50658923c34eb2c0fbe15ee6835005e43ee624d8dedf200"


def sources(root, twitter):
    for line in (BENCH / "support/inputs.sha256").read_text().splitlines():
        digest, path = line.split("  ", 1)
        fmt, name, _ = Path(path).parts
        if fmt == "json":
            data = (root / path).read_bytes()
            if hashlib.sha256(data).hexdigest() != digest:
                raise ValueError(f"changed input for {name}")
            yield name, data
    yield "irregular-tree", tree(0)
    data = twitter.read_bytes()
    if hashlib.sha256(data).hexdigest() != TWITTER_SHA:
        raise ValueError("unexpected twitter.json")
    yield "twitter", data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("twitter", type=Path, help="pinned simdjson twitter.json")
    parser.add_argument("--inputs", type=Path, default=Path(
        os.environ.get("HOSQ_BENCH_READ_DIR", BENCH.parent / "build/bench/read")))
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    dest = BENCH / "reference"
    if not args.check:
        dest.mkdir(exist_ok=True)
    expected = set()
    for name, data in sources(args.inputs, args.twitter):
        doc = json.loads(data)
        for style, indent in (("compact", None), ("pretty", 2)):
            text = json.dumps(doc, ensure_ascii=False, allow_nan=False, indent=indent,
                              separators=(",", ": " if indent else ":"))
            path = dest / f"{name}-{style}.json"
            expected.add(path)
            payload = (text + "\n").encode()
            if args.check:
                if path.read_bytes() != payload:
                    raise ValueError(f"stale reference {path.name}")
            else:
                path.write_bytes(payload)
    if set(dest.glob("*.json")) != expected:
        raise ValueError("unexpected JSON reference files")
    print(f"{len(expected)} JSON references")


if __name__ == "__main__":
    main()
