#!/usr/bin/env bash
# Submit the graph SIR simulation to an already-running Hadoop cluster.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$HERE/common.sh"
MODE=cluster
HADOOP="${HADOOP:-hadoop}"
HDFS="${HDFS:-hdfs}"

stage_graph() {
  if [[ -z "$WORK" ]]; then
    WORK="sir-${TMP##*/}"
    "$HDFS" dfs -mkdir -p .
  fi
  # The run owns its directory, so a failure can remove it without touching earlier results.
  if "$HDFS" dfs -test -e "$WORK"; then die "--work must not already exist: $WORK"; fi
  "$HDFS" dfs -mkdir -p "$WORK"
  CREATED_WORK=$WORK
  log "HDFS working directory: $WORK"
  ADJ_HDFS="$WORK/graph.adj"
  "$HDFS" dfs -copyFromLocal -f "$LOCAL_ADJ" "$ADJ_HDFS"
}

# Reads one SIR counter from a job's console log; an absent counter counts as zero.
counter_value() {
  local state="$1" logfile="$2" value
  value=$(awk -v state="$state" '
    /^[[:space:]]*SIR[[:space:]]*$/ { in_group = 1; next }
    in_group && $0 ~ "^[[:space:]]*" state "=[0-9]+[[:space:]]*$" { sub(/^[^=]*=/, ""); sub(/[[:space:]]+$/, ""); print; exit }
    in_group && !/=/ { in_group = 0 }
  ' "$logfile")
  echo "${value:-0}"
}

# Runs one Streaming job, waits for it to succeed, then sets COUNT_S, COUNT_I and COUNT_R from its counters.
# Usage: run_job NAME streaming-arguments...
run_job() {
  local name="$1" logfile
  shift
  logfile="$TMP/$name.log"
  if ! "$HADOOP" jar "$STREAMING_JAR" "$@" > "$logfile" 2>&1; then
    tail -n 40 "$logfile" >&2
    die "job $name failed"
  fi
  COUNT_S=$(counter_value S "$logfile")
  COUNT_I=$(counter_value I "$logfile")
  COUNT_R=$(counter_value R "$logfile")
}

# Initialization job: map-only, reads the adjacency file and writes the initial vertex records.
run_initialization() {
  run_job init \
    -D mapreduce.job.name=sir-init \
    -D "mapreduce.job.running.map.limit=$REDUCERS" \
    -files "$HERE/mapper" \
    -input "$ADJ_HDFS" -output "$1" \
    -mapper "./mapper init $SEED $PREV" \
    -numReduceTasks 0
}

# Daily job: the mapper re-emits each vertex and its exposures, the reducers apply the day's transition.
# Usage: run_day DAY INPUT OUTPUT INFECTIOUS POPULATION
run_day() {
  local day="$1" input="$2" output="$3" infectious="$4" population="$5"
  run_job "day-$day" \
    -D "mapreduce.job.name=sir-day-$day" \
    -D stream.num.map.output.key.fields=1 \
    -D "mapreduce.job.running.map.limit=$REDUCERS" \
    -D "mapreduce.job.running.reduce.limit=$REDUCERS" \
    -files "$HERE/mapper,$HERE/reducer" \
    -input "$input" -output "$output" \
    -mapper "./mapper daily" \
    -reducer "./reducer $day $SEED $BETA $K $GAMMA $infectious $population" \
    -numReduceTasks "$REDUCERS"
}

# Removes an HDFS directory that is no longer needed.
discard() {
  "$HDFS" dfs -rm -r -f -skipTrash "$1" > /dev/null 2>&1 || true
}


parse_options "$@"
validate_options
find_streaming_jar
run_simulation
