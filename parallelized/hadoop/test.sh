#!/usr/bin/env bash
# Run the Streaming workers locally with the Program 3 mapper | sort | reducer pipeline.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$HERE/common.sh"
MODE=local
export LC_ALL=C

stage_graph() {
  if [[ -z "$WORK" ]]; then
    WORK=$TMP
    return
  fi
  local parent=$WORK existed=1
  [[ -d "$parent" ]] || existed=0
  mkdir -p -- "$parent"
  WORK=$(mktemp -d "$parent/sir.XXXXXXXX")
  if (( existed )); then CREATED_WORK=$WORK; else CREATED_WORK=$parent; fi
}

# Convert Streaming counter messages into the same totals used by the cluster driver.
read_counts() {
  read -r COUNT_S COUNT_I COUNT_R < <(awk -F, '
    $1 == "reporter:counter:SIR" { count[$2] += $3 }
    END { printf "%.0f %.0f %.0f\n", count["S"], count["I"], count["R"] }
  ' "$TMP/counters")
}

with_counters() {
  "$@" 2>> "$TMP/counters" || { cat "$TMP/counters" >&2; return 1; }
}

run_initialization() {
  : > "$TMP/counters"
  with_counters "$HERE/mapper" init "$SEED" "$PREV" < "$LOCAL_ADJ" > "$1"
  read_counts
}

run_day() {
  local day="$1" input="$2" output="$3" i
  local -a reduce=("$HERE/reducer" "$day" "$SEED" "$BETA" "$K" "$GAMMA" "$4" "$5")
  : > "$TMP/counters"
  if (( REDUCERS == 1 )); then
    "$HERE/mapper" daily < "$input" | sort -t $'\t' -k1,1 | with_counters "${reduce[@]}" > "$output"
  else
    # Route all records for an ID to the same local partition, then sort each partition.
    for ((i=0; i<REDUCERS; ++i)); do : > "$TMP/part-$i"; done
    "$HERE/mapper" daily < "$input" | awk -F '\t' -v dir="$TMP" -v n="$REDUCERS" '
      { print > (dir "/part-" ($1 % n)) }
    '
    : > "$output"
    for ((i=0; i<REDUCERS; ++i)); do
      sort -t $'\t' -k1,1 "$TMP/part-$i" | with_counters "${reduce[@]}" >> "$output"
    done
  fi
  read_counts
}

discard() { rm -rf -- "$1"; }

parse_options "$@"
validate_options
run_simulation
