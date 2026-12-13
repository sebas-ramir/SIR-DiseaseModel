#!/usr/bin/env bash
# Times the MPI simulation for each dataset and rank count, TRIALS times each.
# Every trial is compared with the sequential results first, and the script stops if one is different.
# Results are added to parallelized/mpi/results/:
#   trials.csv             one row per trial: total, load, simulation, compute and communication time (ms)
#   benchmark_medians.csv  per dataset, machine count and rank count, the trial with the median total time
#   benchmark.log          everything printed
# Usage: ./benchmark.sh [DATASET ...]          (default: graph 5000 500000 5000000 pokec)
#        NPS="1 2 4 8" TRIALS=3 ./benchmark.sh  (these are the defaults)
# On the lab machines, start the MPI ring first: CSSmpdboot -n 4 -v   (mpdallexit when done)
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BASELINES="$HERE/../../sequential/results"
RESULTS="$HERE/results"
NPS="${NPS:-1 2 4 8}"
TRIALS="${TRIALS:-3}"
DATASETS=("$@")
(( $# )) || DATASETS=(graph 5000 500000 5000000 pokec)

mkdir -p "$RESULTS"
LOG="$RESULTS/benchmark.log"
CSV="$RESULTS/trials.csv"
OUT="$RESULTS/last-run.csv"
ERR="$RESULTS/last-run.err"
[[ -s "$CSV" ]] || echo "dataset,ranks,nodes,trial,total_ms,load_ms,simulation_ms,compute_ms,communication_ms" > "$CSV"

echo "=== $(date) on $(hostname): datasets ${DATASETS[*]}, ranks $NPS, $TRIALS trials" | tee -a "$LOG"
for dataset in "${DATASETS[@]}"; do
  for np in $NPS; do
    for (( trial = 1; trial <= TRIALS; trial++ )); do
      echo "./run.sh $np $dataset   (trial $trial of $TRIALS)" | tee -a "$LOG"
      "$HERE/run.sh" "$np" "$dataset" > "$OUT" 2> "$ERR" || { tee -a "$LOG" < "$ERR"; exit 1; }
      tee -a "$LOG" < "$ERR"
      if ! cmp -s "$OUT" "$BASELINES/$dataset.csv"; then
        echo "error: output differs from sequential/results/$dataset.csv" | tee -a "$LOG"
        exit 1
      fi
      echo "verified against $dataset.csv" | tee -a "$LOG"

      # pick the numbers out of the [METRIC] lines and add one row to trials.csv
      awk -v d="$dataset" -v np="$np" -v t="$trial" '
        /Elapsed time/       { total = $5 }
        /Loading time/       { load = $5 }
        /Simulation time/    { sim = $5 }
        /Compute time/       { compute = $7 }
        /Communication time/ { comm = $7 }
        /compute nodes/      { nodes = $8 }
        END { print d "," np "," nodes "," t "," total "," load "," sim "," compute "," comm }
      ' "$ERR" >> "$CSV"
    done
  done
done
rm -f "$OUT" "$ERR"

# median trial (by total time) for each dataset, machine count and rank count
tail -n +2 "$CSV" | sort -t, -k1,1 -k3,3n -k2,2n -k5,5g | awk -F, '
  { key = $1 "," $3 "," $2; n[key]++; row[key, n[key]] = $0; if (n[key] == 1) order[++keys] = key }
  END {
    print "dataset,ranks,nodes,trial,median_total_ms,load_ms,simulation_ms,compute_ms,communication_ms"
    for (k = 1; k <= keys; k++) print row[order[k], int((n[order[k]] + 1) / 2)]
  }' > "$RESULTS/benchmark_medians.csv"

echo "" | tee -a "$LOG"
tee -a "$LOG" < "$RESULTS/benchmark_medians.csv"
