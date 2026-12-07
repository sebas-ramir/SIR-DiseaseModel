#!/bin/bash
# run_sir.sh - launches the MASS SIR simulation
# Usage: ./run_sir.sh graphFile [beta K gamma prev seed maxDays outFile]
# Example: ./run_sir.sh data/test/test20.txt 0.05 10 0.10 0.01 12345 50 test20.csv

set -e

MASS_DIR="${MASS_DIR:-../..}"
export LD_LIBRARY_PATH="$MASS_DIR/ubuntu:$MASS_DIR/ubuntu/ssh2/lib:${LD_LIBRARY_PATH:-}"

# --- Edit cluster configuration---
BIN=./sir                    # compiled binary name
MUSER="$USER"
MPASS="${MASS_PASS:-}"       # export MASS_PASS before running, dont want to hard-code it
MACHINES=./machinefile.txt
PORT=12345
NPROC=4
NTHR=2
# -----------------------------------

GRAPH="${1:?Usage: $0 graphFile [beta K gamma prev seed maxDays outFile]}"
shift

[ -x "$BIN" ]       || { echo "Binary not found: $BIN (build first)" >&2; exit 1; }
[ -r "$GRAPH" ]     || { echo "Cannot read graph: $GRAPH" >&2; exit 1; }
[ -r "$MACHINES" ]  || { echo "Cannot read machinefile: $MACHINES" >&2; exit 1; }
[ -n "$MPASS" ]     || { echo "Set MASS_PASS first: export MASS_PASS=..." >&2; exit 1; }

# Use absolute path
GRAPH="$(readlink -f "$GRAPH")"

# Remaining args are the optional SIR params, passed through positionally
"$BIN" "$MUSER" "$MPASS" "$MACHINES" "$PORT" "$NPROC" "$NTHR" "$GRAPH" "$@"