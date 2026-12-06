#!/usr/bin/env bash
# Sequential by design: no parallel compilation or concurrent timings.
set -euo pipefail
src=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
repo=${HOSQ_ROOT:-$(git -C "$src" rev-parse --show-toplevel)}
: "${GLAZE_INCLUDE:?Set to the include directory of Glaze v9.1.0}"
out=${1:-"$PWD/glaze-review-results"}
mkdir -p "$out"
out=$(CDPATH= cd -- "$out" && pwd)
python=${PYTHON:-python3}
export PYTHONDONTWRITEBYTECODE=1
cxx=${CXX:-clang++}
rounds=${ROUNDS:-8}
processes=${PROCESSES:-2}
profiles=${PROFILES:-"legacy wide ordered unicode wide64 sparse-short long-mixed64"}
counts=${COUNTS:-"100 1000 10000"}
pre=${HOSQ_REF:-$(git -C "$repo" rev-parse HEAD)}
"$cxx" --version > "$out/compiler.txt"
{
  echo "hosq=$pre"
  echo "uname=$(uname -smr)"
  echo "cpu=$(sysctl -n machdep.cpu.brand_string 2>/dev/null || uname -m)"
  echo "flags=-std=c++23 -O3 -DNDEBUG"
  echo "started_utc=$(date -u +%FT%TZ)"
  echo "rounds=$rounds processes=$processes profiles=$profiles counts=$counts"
  echo "load_before=$(uptime)"
  echo "python=$("$python" --version 2>&1)"
} > "$out/metadata.txt"
# Deliberately use the target tree's headers, as identified above. Do not
# edit that tree or advance its HEAD while running this experiment.
"$cxx" -std=c++23 -O3 -DNDEBUG -I"$repo/include" -I"$GLAZE_INCLUDE" \
  "$src/compare.cc" -o "$out/compare"
needs_int64() {
  case "$1" in
    wide64|long-mixed64) return 0 ;;
    *) return 1 ;;
  esac
}
for profile in $profiles; do
  if needs_int64 "$profile"; then
    "$cxx" -std=c++23 -O3 -DNDEBUG -DHOSQ_REVIEW_INT64 -I"$repo/include" -I"$GLAZE_INCLUDE" \
      "$src/compare.cc" -o "$out/compare64"
    break
  fi
done
# shellcheck disable=SC2086
"$python" "$src/fixtures.py" make "$out/inputs" --profiles $profiles --rows $counts \
  > "$out/fixtures.csv"
mkdir -p "$out/timings" "$out/writers"
for profile in $profiles; do
 for n in $counts; do
   dir="$out/inputs/$profile/$n"
   exe="$out/compare"
   if needs_int64 "$profile"; then exe="$out/compare64"; fi
   for spec in json bson cbor cbor-packed msgpack toml toml-inline yaml; do
     fmt=${spec%%-*}
     input="$dir/input.$fmt"
     if [ "$spec" = toml-inline ]; then input="$dir/inline.toml"; fi
     key="$profile-$n-$spec"
     for ((proc=0;proc<processes;proc++)); do
        local_mode="$fmt"
        if [ "$spec" = cbor-packed ]; then local_mode=cbor-packed; fi
        "$exe" "$local_mode" "$input" "$dir/input.json" \
            "$out/writers/$key" "$rounds" "$((${PAIR_SEED:-13871}+proc))" \
            > "$out/timings/$key.run$proc.csv"
     done
     "$python" "$src/fixtures.py" verify-writers "$dir/input.json" "$out/writers/$key" \
        > "$out/writers/$key/verified.csv"
   done
 done
done
"$python" "$src/validation.py" "$out/compare" "$out/negative-fixtures"   > "$out/validation.csv"
echo "load_after=$(uptime)" >> "$out/metadata.txt"
echo "finished_utc=$(date -u +%FT%TZ)" >> "$out/metadata.txt"
"$python" "$src/summarize.py" "$out/timings" > "$out/summary.csv"
