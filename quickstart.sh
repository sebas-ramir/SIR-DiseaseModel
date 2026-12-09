#!/usr/bin/env bash
#
# quickstart.sh - give every teammate the same datasets in the same places.
#
# Downloads the Pokec and synthetic graphs from this repository's GitHub releases
# (pokec-data and synthetic-data), extracts them into data/pokec/ and data/synthetic/,
# checks every file against the SHA-256 recorded in
# sequential/results/manifest.json, builds the sequential runner, and
# checks it against the saved baseline. Safe to re-run: files that are already present
# and correct are skipped, and anything missing or corrupted is downloaded again.
#
# Usage from the repository root: ./quickstart.sh
# Needs: curl, gzip, sha256sum (or shasum), g++ (override with CXX=...), 7 GiB of free disk space for a fresh setup.

set -euo pipefail

REPO="sebas-ramir/SIR-DiseaseModel"
BASE_URL="https://github.com/${REPO}/releases/download"
CXX="${CXX:-g++}"

cd "$(dirname "${BASH_SOURCE[0]}")"
MANIFEST="sequential/results/manifest.json"

# release tag, then the extracted file's path. The release asset is that file's name plus ".gz".
DATASETS=(
  "pokec-data data/pokec/soc-pokec-profiles.txt"
  "pokec-data data/pokec/soc-pokec-relationships.txt"
  "pokec-data data/pokec/pokec.adj"
  "synthetic-data data/synthetic/graph/graph.adj"
  "synthetic-data data/synthetic/5000/5000_profiles.txt"
  "synthetic-data data/synthetic/5000/5000_relationships.txt"
  "synthetic-data data/synthetic/5000/5000.adj"
  "synthetic-data data/synthetic/500000/500000_profiles.txt"
  "synthetic-data data/synthetic/500000/500000_relationships.txt"
  "synthetic-data data/synthetic/500000/500000.adj"
  "synthetic-data data/synthetic/5000000/5000000_profiles.txt"
  "synthetic-data data/synthetic/5000000/5000000_relationships.txt"
  "synthetic-data data/synthetic/5000000/5000000.adj"
)
# Already tracked in git; only verified here.
TRACKED_INPUTS=("data/synthetic/graph/graph.txt")

die() { echo "error: $*" >&2; exit 1; }

sha256() {
  if command -v sha256sum >/dev/null 2>&1; then
    sha256sum "$1" | cut -d' ' -f1
  else
    shasum -a 256 "$1" | cut -d' ' -f1
  fi
}

# Prints the SHA-256 the manifest records for a repository-relative path.
expected_hash() {
  local hash
  hash=$(grep -o "\"$1\": \"[0-9a-f]\{64\}\"" "$MANIFEST" | head -n 1 | grep -o '[0-9a-f]\{64\}' || true)
  [[ -n "$hash" ]] || die "no SHA-256 for $1 in $MANIFEST"
  printf '%s' "$hash"
}

check_prerequisites() {
  local missing=()
  command -v curl >/dev/null 2>&1 || missing+=("curl")
  command -v gzip >/dev/null 2>&1 || missing+=("gzip")
  command -v sha256sum >/dev/null 2>&1 || command -v shasum >/dev/null 2>&1 || missing+=("sha256sum")
  command -v "$CXX" >/dev/null 2>&1 || missing+=("$CXX (a C++17 compiler)")
  if (( ${#missing[@]} > 0 )); then
    die "missing required tools: ${missing[*]}"
  fi
  [[ -f "$MANIFEST" ]] || die "$MANIFEST not found. Run this script from a full clone of the repository (git pull if it is missing)."

  # Warn when something still has to be downloaded and space is tight.
  local entry path need_download=0
  for entry in "${DATASETS[@]}"; do
    path="${entry#* }"
    [[ -f "$path" ]] || need_download=1
  done
  if (( need_download )); then
    local free_kb
    free_kb=$(df -Pk . | awk 'NR==2 {print $4}')
    if (( free_kb < 7 * 1024 * 1024 )); then
      echo "warning: only $(( free_kb / 1024 )) MiB free. Allow 7 GiB for a fresh setup, including extraction." >&2
    fi
  fi
}

# fetch TAG PATH: make PATH exist with the manifest's SHA-256, downloading it if needed.
fetch() {
  local tag="$1" path="$2" want got gz
  want=$(expected_hash "$path")
  gz="${path}.gz"

  if [[ -f "$path" ]]; then
    got=$(sha256 "$path")
    if [[ "$got" == "$want" ]]; then
      echo "  ok       $path"
      return
    fi
    echo "  corrupt  $path (checksum differs); downloading it again"
  fi

  mkdir -p "$(dirname "$path")"
  rm -f "$gz" "${path}.tmp"
  echo "  download $path"
  curl -fL --retry 3 --retry-delay 2 --progress-bar -o "$gz" "${BASE_URL}/${tag}/$(basename "$gz")" \
    || { rm -f "$gz"; die "download failed: ${BASE_URL}/${tag}/$(basename "$gz")"; }
  gzip -dc "$gz" > "${path}.tmp" || { rm -f "$gz" "${path}.tmp"; die "could not extract $gz"; }
  got=$(sha256 "${path}.tmp")
  if [[ "$got" != "$want" ]]; then
    rm -f "$gz" "${path}.tmp"
    die "checksum mismatch for $path (expected $want, got $got)"
  fi
  mv "${path}.tmp" "$path"
  rm -f "$gz"
}

echo "== Checking prerequisites"
check_prerequisites

echo "== Datasets"
for entry in "${DATASETS[@]}"; do
  fetch "${entry%% *}" "${entry#* }"
done
for path in "${TRACKED_INPUTS[@]}"; do
  [[ -f "$path" ]] || die "$path is missing; run: git checkout -- $path"
  if [[ "$(sha256 "$path")" == "$(expected_hash "$path")" ]]; then
    echo "  ok       $path"
  else
    die "$path does not match the manifest; run: git checkout -- $path"
  fi
done

echo "== Building the sequential runner"
mkdir -p build
"$CXX" -std=c++17 -O2 -ffp-contract=off sequential/sequential_run.cpp -o build/sequential_run

echo "== Checking the runner against the saved baseline"
BASELINE="sequential/results/graph.csv"
if [[ -f "$BASELINE" ]]; then
  if ./build/sequential_run graph --adj data/synthetic/graph/graph.adj --format csv 2>/dev/null | diff -q - "$BASELINE" >/dev/null; then
    echo "  PASS     graph output matches $BASELINE"
  else
    die "FAIL: graph output differs from $BASELINE"
  fi
else
  echo "  skipped  $BASELINE not found"
fi

cat <<'EOF'

Done. Data layout:
  data/pokec/       soc-pokec-profiles.txt  soc-pokec-relationships.txt  pokec.adj
  data/synthetic/graph/   graph.txt  graph.adj
  data/synthetic/<nodes>/ <nodes>_profiles.txt  <nodes>_relationships.txt  <nodes>.adj  (5000, 500000, 5000000)
  build/            sequential_run

Try:  ./build/sequential_run graph --adj data/pokec/pokec.adj --prev=0 --maxIter=1
EOF
