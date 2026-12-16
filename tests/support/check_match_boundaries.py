#!/usr/bin/env python3
"""Only Variant may consume a matching decoder."""

import argparse
import subprocess
import sys


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("compiler", "compiler-id", "standard", "source", "include", "fast-float"):
        parser.add_argument("--" + option, required=True)
    args = parser.parse_args()
    msvc = args.compiler_id == "MSVC"
    if msvc:
        flags = ["/nologo", "/Zs", "/EHsc", f"/std:{args.standard}", f"/I{args.include}"]
    else:
        flags = ["-fsyntax-only", f"-std={args.standard}", f"-I{args.include}"]
    command = [args.compiler, *flags, f"-DHOSQ_USE_FAST_FLOAT={args.fast_float}"]
    subprocess.run([*command, args.source], check=True)
    for schema in ("ROOT", "ARRAY", "MAPPING", "OPTIONAL", "NESTED"):
        result = subprocess.run([*command, "-DHOSQ_MATCH_" + schema, args.source],
                                capture_output=True, text=True)
        if result.returncode != (2 if msvc else 1):
            sys.exit(f"Expected rejection for {schema}, got {result.returncode}\n"
                     f"{result.stdout}{result.stderr}")


if __name__ == "__main__":
    main()
