"""Generate one reproducible JSON DOM tree per benchmark seed."""

import argparse
import hashlib
import json
import random
import string
import sys

SHA256 = (
    "cdb49db3ef3c94e8aec4a976ddb9db4f1d6c44df8ed1366211ce645c78a352ce",
    "8e4260641b366ca611814e1cf50c66cb8278e2ba385dd88c7881026ddc106363",
    "40b2820494947102747cec13016e551bee840f91399f4aaf3d9ec9c8a7be1123",
    "8caa8072ad3a69179f17d53007309fa63bc64fd1a9d09f52ed04656429348b32",
    "7db0f4f13ec7365a614f4cb05615f3cb305f4502caf48f358233bd1543317608",
    "73e1de8f3f1b9d0fcf2f38d28315d23dfa6bae7a93dd0722e63fe096ddb29b7b",
    "2083cddba28611be7236c8934c8c2518f8b3635578dfb21503b483a36c6ff30a",
)
DEFAULT_SEEDS = len(SHA256)
WORDS = "id name type parent version enabled count path label tags min max x y z".split()
# Preserve the token widths and RNG draws of the original mixed-text tree.
# Plain ASCII isolates the nested shapes from escapes and multibyte text.
LABELS = ("field", "column", "region", "xy", "attribute_name", "unit", "source",
          "row", "document_reference")
SYMBOLS = ("->", "::", "==", "..", "path", "[]", "offset")


def tree(seed=0):
    rng = random.Random(seed)

    def token(n):
        return "".join(rng.choices(string.ascii_letters + string.digits, k=n))

    def key():
        # Reuse some field names across objects, with no fixed position suffix.
        mode = rng.randrange(10)
        if mode < 3:
            return rng.choice(WORDS)
        name = token(rng.randint(1, 15))
        if mode < 6:
            return name
        part = rng.choice((WORDS, WORDS, LABELS, SYMBOLS))
        return rng.choice(part) + rng.choice(("_", "-", ".", "")) + name

    def leaf():
        mode = rng.randrange(12)
        if mode == 0:
            return None
        if mode == 1:
            return bool(rng.getrandbits(1))
        if mode < 4:
            return rng.randint(-9999, 9999)
        if mode == 4:
            return rng.randint(-(1 << 62), (1 << 62) - 1)
        if mode < 8:
            exponent = rng.randint(-45, 30) if mode == 7 else -rng.randint(1, 7)
            return float(f"{rng.randint(-99999999, 99999999)}e{exponent}")
        if mode == 8:
            return token(rng.randrange(24))
        words = [token(rng.randint(1, 12)) for _ in range(rng.randint(2, 8))]
        parts = (LABELS, SYMBOLS, LABELS + SYMBOLS)[mode - 9]
        for _ in range(rng.randint(1, 4)):
            words.insert(rng.randrange(len(words) + 1), rng.choice(parts))
        return " ".join(words)

    def branch(depth):
        if depth == 15 or (depth >= 6 and rng.randrange(5) < 2):
            return leaf()
        size = rng.choice((0, 1, 1, 2, 2, 2, 3, 5))
        if rng.randrange(2):
            return [branch(depth + 1) for _ in range(size)]
        obj = {}
        while len(obj) < size:
            name = key()
            if name not in obj:
                obj[name] = branch(depth + 1)
        return obj

    roots = [branch(1) for _ in range(12)]
    data = json.dumps(
        roots, ensure_ascii=False, allow_nan=False, separators=(",", ":")
    ).encode()
    if not data.isascii() or b"\\" in data:
        raise ValueError("tree strings must be plain ASCII without JSON escapes")
    if 0 <= seed < DEFAULT_SEEDS and hashlib.sha256(data).hexdigest() != SHA256[seed]:
        raise ValueError(f"unexpected irregular tree for seed {seed}")
    return data


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--seed", type=int, default=0)
    sys.stdout.buffer.write(tree(parser.parse_args().seed))
