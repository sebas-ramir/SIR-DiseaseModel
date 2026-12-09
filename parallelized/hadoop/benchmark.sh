#!/usr/bin/env bash
# DISPOSABLE COURSE CLUSTER ONLY: reformats HDFS once, runs every trial, then stops the cluster.
#
# Usage: ./benchmark.sh WORKERS [DATASET...]
#   WORKERS   a worker list in $HADOOP_HOME/etc/hadoop/ (4 nodes matches the MASS configuration)
#   DATASET   graph 5000 500000 5000000 pokec (default: all)
#
# Runs each dataset TRIALS times (1) with two reducers per node (MASS: 4 processes x 2 threads), checks every
# trajectory against the sequential baseline, and saves the trials and median elapsed times in results/
# (results/nodes-N/ for other node counts). A repeated command skips the trials already verified.
set -euo pipefail
export LC_ALL=C
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$HERE/common.sh"
HDFS="${HDFS:-hdfs}"

TASKS_PER_NODE=2
TRIALS=1  # runs per dataset; the median is the middle one when TRIALS is odd
ALL_DATASETS=(graph 5000 500000 5000000 pokec)
BASELINES=sequential/results


# ---------------------------------------------------------------------------
# Trials
# ---------------------------------------------------------------------------

done_trial() { [[ -f "$progress/$1-$2.csv" ]]; }

complete() {
  local trial
  for (( trial = 1; trial <= TRIALS; trial++ )); do done_trial "$1" "$trial" || return 1; done
}

# Runs one trial and keeps its timing row and log only if the trajectory matches the baseline.
run_trial() {
  local dataset=$1 trial=$2 work="sir-bench-$$-$1-$2"
  local adj
  adj=$(dataset_adjacency "$dataset")
  log "$dataset  trial $trial/$TRIALS on $nodes node(s), $reducers reducers"
  rm -f "$scratch"/*
  if ! "$HERE/run.sh" --adj "$adj" "${params[@]}" --nodes "$nodes" --reducers "$reducers" --work "$work" \
       --format csv --output "$scratch/trajectory.csv" --benchmark-csv "$scratch/row.csv" 2> "$scratch/log"; then
    tail -n 40 "$scratch/log" >&2
    die "$dataset trial $trial failed"
  fi
  "$HDFS" dfs -rm -r -f -skipTrash "$work" > /dev/null 2>&1 || true
  cmp -s "$scratch/trajectory.csv" "$BASELINES/$dataset.csv" ||
    die "$dataset trial $trial differs from its verified trajectory"
  mv "$scratch/log" "$progress/$dataset-$trial.log"
  mv "$scratch/row.csv" "$progress/$dataset-$trial.csv"  # marks the trial as done, so it goes last
}


# ---------------------------------------------------------------------------
# Results
# ---------------------------------------------------------------------------

# Prints "total_ms trial" for the median of a dataset's trials.
median_of() {
  local trial
  for (( trial = 1; trial <= TRIALS; trial++ )); do
    awk -F, -v trial="$trial" '
      NR == 1 { for (i = 1; i <= NF; ++i) col[$i] = i }
      NR == 2 { print $(col["total_ms"]), trial }
    ' "$progress/$1-$trial.csv"
  done | sort -k1,1n -k2,2n | sed -n "$(( (TRIALS + 1) / 2 ))p"
}

# Rewrites the two result files. Datasets measured here replace their rows; the others are kept.
publish() {
  local dataset trial elapsed
  mkdir -p "$out/logs"
  echo "dataset,trial,hostname,$BENCHMARK_HEADER" > "$scratch/benchmarks.csv"
  echo 'dataset,hostname,trials,median_trial,median_total_ms' > "$scratch/benchmark_medians.csv"
  for dataset in "${ALL_DATASETS[@]}"; do
    if complete "$dataset"; then
      for (( trial = 1; trial <= TRIALS; trial++ )); do
        printf '%s,%s,%s,%s\n' "$dataset" "$trial" "$csv_host" "$(sed -n '2p' "$progress/$dataset-$trial.csv")" \
          >> "$scratch/benchmarks.csv"
        cp "$progress/$dataset-$trial.log" "$out/logs/"
      done
      read -r elapsed trial <<< "$(median_of "$dataset")"
      printf '%s,%s,%s,%s,%s\n' "$dataset" "$csv_host" "$TRIALS" "$trial" "$elapsed" >> "$scratch/benchmark_medians.csv"
    else
      local name
      for name in benchmarks.csv benchmark_medians.csv; do
        if [[ -f "$out/$name" ]]; then
          awk -F, -v d="$dataset" 'NR > 1 && $1 == d' "$out/$name" >> "$scratch/$name"
        fi
      done
    fi
  done
  mv "$scratch/benchmarks.csv" "$scratch/benchmark_medians.csv" "$out/"
}


# ---------------------------------------------------------------------------
# Suite
# ---------------------------------------------------------------------------

cleanup() {
  if (( cluster_started )); then stop_course_cluster 8>&- || log "warning: could not stop the cluster"; fi
  rm -rf -- "$scratch"
  # A run that verified nothing leaves nothing behind.
  if [[ -d "$progress" ]] && ! compgen -G "$progress/*.csv" > /dev/null; then rm -rf -- "$progress"; fi
}

(( $# >= 1 )) || die "usage: benchmark.sh WORKERS [DATASET...] (reformats HDFS)"
workers=$1
shift
datasets=("$@")
(( ${#datasets[@]} )) || datasets=("${ALL_DATASETS[@]}")
for dataset in "${datasets[@]}"; do
  [[ " ${ALL_DATASETS[*]} " == *" $dataset "* ]] || die "unknown dataset '$dataset' (choose from: ${ALL_DATASETS[*]})"
done

# Everything is checked before the cluster is touched.
check_course_cluster "$workers"
find_streaming_jar
nodes=$NODE_COUNT
reducers=$((nodes * TASKS_PER_NODE))
cd "$HERE/../.."
for tool in sha256sum flock make; do
  command -v "$tool" > /dev/null || die "missing required tool: $tool"
done
make -s -C "$HERE" all >&2

params=()
for key in beta K gamma prev seed maxIter; do
  value=$(manifest_value parameters "$key")
  params+=("--$key=$value")
done
log "Checking inputs and reference trajectories"
for dataset in "${datasets[@]}"; do
  adj=$(dataset_adjacency "$dataset")
  verify_hash "$adj" "$(manifest_value "$dataset" "$adj")"
  verify_hash "$BASELINES/$dataset.csv" "$(manifest_value "$dataset" trajectory_sha256)"
done

mkdir -p build
exec 8> build/.hadoop-benchmark.lock
flock -n 8 || die "another Hadoop benchmark is already running"

out=parallelized/hadoop/results
progress=$out/.progress-n$nodes
if (( nodes != 4 )); then out=$out/nodes-$nodes; fi
host=$(hostname)
csv_host=$(csv_quote "$host")
scratch=$(mktemp -d)
cluster_started=0
trap cleanup EXIT
trap 'exit 1' HUP INT TERM

# Saved trials only count if they were measured with the same code, parameters, workers and host.
fingerprint=$({ cat "$HERE"/*.cpp "$HERE"/*.h "$HERE"/*.sh "$HERE"/Makefile sequential/*.h sequential/graph_input.cpp \
                    "$MANIFEST" "$WORKERS_FILE"; echo "$host"; } | sha256sum)
if [[ -d "$progress" && "$(cat "$progress/fingerprint" 2>/dev/null)" != "$fingerprint" ]]; then
  log "Code, parameters, workers or host changed: discarding the saved trials"
  rm -rf -- "$progress"
fi
mkdir -p "$progress"
echo "$fingerprint" > "$progress/fingerprint"

for dataset in "${datasets[@]}"; do
  for (( trial = 1; trial <= TRIALS; trial++ )); do
    if done_trial "$dataset" "$trial"; then
      log "$dataset  trial $trial/$TRIALS already verified, skipping"
      continue
    fi
    if (( ! cluster_started )); then
      # The Hadoop daemons must not inherit the lock, or it would outlive this script.
      start_course_cluster 8>&-
      cluster_started=1
    fi
    run_trial "$dataset" "$trial"
  done
  publish
  read -r elapsed trial <<< "$(median_of "$dataset")"
  log "[METRIC] $dataset median elapsed time = $elapsed ms"
done

rm -rf -- "$progress"
log "Saved results in $out/"
