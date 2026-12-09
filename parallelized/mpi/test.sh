#!/usr/bin/env bash
# Checks that the MPI output is exactly the same as the sequential results.
# Usage: ./test.sh [DATASET ...]              (default: graph 5000)
#        NPS="1 2 4 8" ./test.sh 500000 pokec  (rank counts to try, default "1 2 4")
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BASELINES="$HERE/../../sequential/results"
NPS="${NPS:-1 2 4}"
DATASETS=("$@")
(( $# )) || DATASETS=(graph 5000)

failed=0
for dataset in "${DATASETS[@]}"; do
  for np in $NPS; do
    if "$HERE/run.sh" "$np" "$dataset" > /tmp/mpi-test-$$.csv 2> /tmp/mpi-test-$$.err &&
       cmp -s /tmp/mpi-test-$$.csv "$BASELINES/$dataset.csv"; then
      echo "PASS  $dataset  np=$np"
    else
      echo "FAIL  $dataset  np=$np"
      tail -n 5 /tmp/mpi-test-$$.err
      failed=1
    fi
  done
done
rm -f /tmp/mpi-test-$$.csv /tmp/mpi-test-$$.err
exit "$failed"
