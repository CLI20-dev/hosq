"""Derive DOM stress cases from the pinned compact Twitter and GeoNames inputs."""

import hashlib
import json
import random
import re
from collections import defaultdict

from record_boundary.generate import COMPACT, fixtures

SCALAR = re.compile(rb'"(?:[^"\\]|\\.)*"|true|false|null|-?\d+(?:\.\d+)?(?:[eE][+-]?\d+)?')


def cases(compact, geonames):
    if hashlib.sha256(compact).hexdigest() != COMPACT:
        raise ValueError("wrong compact Twitter input")

    # The input is compact. Only key tokens are immediately followed by ':'.
    leaves = [
        m for m in SCALAR.finditer(compact) if not compact.startswith(b":", m.end())
    ]
    if len(leaves) != 11600:
        raise ValueError("unexpected Twitter leaf count")

    def replace(values):
        chunks = []
        pos = 0
        for m, value in zip(leaves, values, strict=True):
            chunks.extend((compact[pos:m.start()], value))
            pos = m.end()
        chunks.append(compact[pos:])
        return b"".join(chunks)

    yield "twitter-digits", replace(bytes([48 + i % 10]) for i in range(len(leaves)))

    # Shuffle complete tokens within byte lengths. Keep all delimiters in place.
    buckets = defaultdict(list)
    for m in leaves:
        buckets[len(m[0])].append(m[0])
    rng = random.Random(8921)
    for pool in buckets.values():
        rng.shuffle(pool)
        pool.reverse()
    yield "twitter-shuffle", replace(buckets[len(m[0])].pop() for m in leaves)

    # Use the original wire spelling, including every escape.
    text = json.loads(compact)["statuses"][65]["text"]
    token = next(
        m[0] for m in leaves if m[0].startswith(b'"') and json.loads(m[0]) == text
    )
    wrapped = b"[" + token + b"]"
    if len(wrapped) != 338 or wrapped.count(b"\\n") != 8:
        raise ValueError("unexpected mixed UTF-8 string")
    yield "utf8-newlines", wrapped
    yield "utf8-plain", wrapped.replace(b"\\n", b"xx")

    for name, raw in fixtures():
        if name in ("flat32", "one32", "width8", "width9"):
            yield "record-" + name, raw

    # One broad object can mislead a prefix-only routing heuristic.
    prefix = json.dumps({f"fld{i}": i for i in range(32)}, separators=(",", ":"))
    yield "prefix-geonames", b"[" + prefix.encode() + b"," + geonames + b"]"
    yield "mixed-geonames", b"[" + (compact + b",") * 4 + geonames + b"]"
