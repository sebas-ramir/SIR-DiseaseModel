#!/usr/bin/env bash
# Runs the MPI simulation once with NP ranks on one of the five team graphs.
# Usage: ./run.sh NP DATASET [beta K gamma prev seed maxIter]
# DATASET is graph, 5000, 500000, 5000000 or pokec (the same .adj files the sequential and Hadoop runs use).
# day,S,I,R goes to stdout and the times to stderr.
# On the lab machines, start the MPI ring first: CSSmpdboot -n 4 -v
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DATA="$HERE/../../data"

if (( $# < 2 )); then
  echo "usage: ./run.sh NP DATASET [beta K gamma prev seed maxIter]" >&2
  exit 2
fi
NP=$1
case "$2" in
  graph|5000|500000|5000000) FILE="$DATA/synthetic/$2/$2.adj" ;;
  pokec) FILE="$DATA/pokec/pokec.adj" ;;
  *) echo "error: unknown dataset '$2'" >&2; exit 2 ;;
esac
shift 2
[[ -f "$FILE" ]] || { echo "error: missing $FILE (run ./prepare.sh, or ./quickstart.sh for pokec)" >&2; exit 1; }

make -s -C "$HERE" sir_mpi >&2
echo "mpirun -np $NP sir_mpi $FILE $*" >&2
exec mpirun -np "$NP" "$HERE/sir_mpi" "$FILE" "$@"
