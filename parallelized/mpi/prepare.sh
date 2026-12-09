#!/usr/bin/env bash
# Makes the prepared adjacency file of each synthetic dataset, once:
#   data/synthetic/graph/graph.adj   from graph.txt
#   data/synthetic/N/N.adj           from N_profiles.txt and N_relationships.txt
# It uses the Hadoop folder's prepare_graph (built on the sequential readers), then checks each
# file against the SHA-256 hash in sequential/results/manifest.json, so it is the same file the
# other implementations use. Pokec's pokec.adj comes from ./quickstart.sh.
# Usage: ./prepare.sh [DATASET ...]   (default: graph 5000 500000 5000000)
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
MANIFEST="$REPO/sequential/results/manifest.json"
die() { echo "error: $*" >&2; exit 1; }

# Reads the hash of a file from the dataset's section of the manifest. Usage: manifest_hash DATASET PATH
manifest_hash() {
  awk -v section="\"$1\":" -v key="\"$2\":" '
    $1 == section && $2 == "{" { indent = index($0, $1); active = 1; next }
    active && index($0, $1) <= indent { active = 0 }
    active && $1 == key { value = $2; sub(/,$/, "", value); gsub(/"/, "", value); print value; found = 1; exit }
    END { if (!found) exit 1 }
  ' "$MANIFEST" || die "no hash for $2 in the manifest"
}

DATASETS=("$@")
(( ${#DATASETS[@]} )) || DATASETS=(graph 5000 500000 5000000)

make -s -C "$REPO/parallelized/hadoop" prepare_graph
for dataset in "${DATASETS[@]}"; do
  dir="$REPO/data/synthetic/$dataset"
  relative="data/synthetic/$dataset/$dataset.adj"
  out="$REPO/$relative"
  if [[ "$dataset" == graph ]]; then
    input=(--weighted "$dir/graph.txt")
  else
    input=(--profiles "$dir/${dataset}_profiles.txt" --relationships "$dir/${dataset}_relationships.txt")
  fi

  if [[ ! -f "$out" ]]; then
    for file in "${input[@]}"; do
      [[ "$file" == --* || -f "$file" ]] || die "missing $file (run ./quickstart.sh first)"
    done
    # Write to a temporary name so a stopped run never leaves a half-written file behind.
    "$REPO/parallelized/hadoop/prepare_graph" "${input[@]}" > "$out.partial" ||
      { rm -f -- "$out.partial"; die "prepare_graph failed for $dataset"; }
    mv -- "$out.partial" "$out"
    echo "wrote $relative"
  fi

  expected=$(manifest_hash "$dataset" "$relative")
  actual=$(sha256sum "$out")
  [[ "${actual%% *}" == "$expected" ]] || die "$relative does not match the manifest hash (delete it and run again)"
  echo "$relative matches the manifest"
done
