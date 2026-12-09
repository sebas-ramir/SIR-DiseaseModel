# Common arguments and simulation loop for run.sh (HDFS) and test.sh (local files).
die() { echo "error: $*" >&2; exit 1; }
log() { echo "$*" >&2; }
usage() {
  echo "usage: ${0##*/} DATASET | --adj FILE | --weighted FILE | --profiles FILE --relationships FILE" >&2
  echo "  [--work DIR] [--reducers N] [--output FILE] [--beta v] [--K v] [--gamma v] [--prev v] [--seed v] [--maxIter v]" >&2
  echo "  [--format labeled|csv] [--benchmark-csv FILE] [--nodes N]" >&2
  echo "Output is labeled in a terminal and CSV when redirected." >&2
  exit 2
}
ADJ="" WEIGHTED="" PROFILES="" RELATIONSHIPS="" WORK="" OUTPUT=""
FORMAT="" BENCHMARK="" NODES=""
REDUCERS=1
# The same columns sequential_run writes, so every implementation can share one file.
BENCHMARK_HEADER="implementation,mode,compute_nodes,processes,threads,input_format,input_path,relationships_path,vertices,undirected_contacts,beta,K,gamma,prev,seed,maxIter,start_utc,end_utc,load_ms,simulation_ms,total_ms,completed_updates,final_day,final_S,final_I,final_R,stop_reason"

MANIFEST="$HERE/../../sequential/results/manifest.json"

# Reads a scalar from a named object in the line-oriented manifest.
manifest_value() {
  awk -v section="\"$1\":" -v key="\"$2\":" '
    $1 == section && $2 == "{" { indent = index($0, $1); active = 1; next }
    active && index($0, $1) <= indent { active = 0 }
    active && $1 == key {
      value = $2; sub(/,$/, "", value); gsub(/"/, "", value)
      print value; found = 1; exit
    }
    END { if (!found) exit 1 }
  ' "$MANIFEST" || die "missing $2 in manifest section $1"
}

verify_hash() {
  local actual
  actual=$(sha256sum "$1") || die "cannot checksum $1"
  [[ ${actual%% *} == "$2" && -n $2 ]] || die "checksum mismatch for $1"
}

# Repository-relative input for every named run, including benchmark trials.
dataset_adjacency() {
  case "$1" in
    graph|5000|500000|5000000) echo "data/synthetic/$1/$1.adj" ;;
    pokec) echo data/pokec/pokec.adj ;;
    *) die "unknown dataset '$1'" ;;
  esac
}

# Reads the command line into the variables above. Accepts "--name value" and "--name=value".
parse_options() {
  make -s -C "$HERE" all >&2
  local defaults
  defaults=$("$HERE/mapper" defaults)
  read -r BETA K GAMMA PREV SEED MAXITER <<< "$defaults"
  local dataset="" adj_path
  if (( $# )) && [[ "$1" != --* ]]; then
    dataset="$1"
    shift
    adj_path=$(dataset_adjacency "$dataset")
    ADJ="$HERE/../../$adj_path"
  fi
  while (( $# > 0 )); do
    local name="$1" value=""
    [[ "$name" == --* ]] || { echo "error: unexpected argument '$name'" >&2; usage; }
    if [[ "$name" == *=* ]]; then
      value="${name#*=}"
      name="${name%%=*}"
      shift
    else
      (( $# >= 2 )) && [[ "$2" != --* ]] || { echo "error: option $name needs a value" >&2; usage; }
      value="$2"
      shift 2
    fi
    if [[ -n "$dataset" ]]; then
      case "$name" in
        --adj|--weighted|--profiles|--relationships) die "choose a dataset name or an input selector" ;;
      esac
    fi
    case "$name" in
      --adj) ADJ="$value" ;;
      --weighted) WEIGHTED="$value" ;;
      --profiles) PROFILES="$value" ;;
      --relationships) RELATIONSHIPS="$value" ;;
      --work) WORK="$value" ;;
      --output) OUTPUT="$value" ;;
      --reducers) REDUCERS="$value" ;;
      --beta) BETA="$value" ;;
      --K) K="$value" ;;
      --gamma) GAMMA="$value" ;;
      --prev) PREV="$value" ;;
      --seed) SEED="$value" ;;
      --maxIter) MAXITER="$value" ;;
      --format)
        [[ "$value" == labeled || "$value" == csv ]] || die "--format must be labeled or csv"
        FORMAT="$value" ;;
      --benchmark-csv)
        [[ -n "$value" ]] || die "--benchmark-csv needs a file path"
        BENCHMARK="$value" ;;
      --nodes) NODES="$value" ;;
      *) echo "error: unknown option $name" >&2; usage ;;
    esac
  done
  if [[ -n "$dataset" ]]; then
    verify_hash "$ADJ" "$(manifest_value "$dataset" "$adj_path")"
  fi
}

# Normalize an unsigned decimal before using it in shell arithmetic or a worker command.
decimal_option() {
  local value=$1 limit=$2 option=$3
  local LC_ALL=C
  [[ "$value" =~ ^0*([1-9][0-9]*|0)$ ]] || die "invalid integer for $option"
  value=${BASH_REMATCH[1]}
  if (( ${#value} > ${#limit} )) || { (( ${#value} == ${#limit} )) && [[ "$value" > "$limit" ]]; }; then
    die "$option exceeds $limit"
  fi
  echo "$value"
}

# Checks the command line before any data is read or any cluster job is started.
validate_options() {
  local given=0
  [[ -n "$ADJ" ]] && given=$((given + 1))
  [[ -n "$WEIGHTED" ]] && given=$((given + 1))
  [[ -n "$PROFILES" || -n "$RELATIONSHIPS" ]] && given=$((given + 1))
  (( given == 1 )) || die "choose exactly one graph input: --adj, --weighted, or --profiles with --relationships"
  [[ -z "$PROFILES" && -z "$RELATIONSHIPS" ]] || [[ -n "$PROFILES" && -n "$RELATIONSHIPS" ]] ||
    die "--profiles and --relationships must be given together"
  local file
  for file in "$ADJ" "$WEIGHTED" "$PROFILES" "$RELATIONSHIPS"; do
    [[ -z "$file" || ( -f "$file" && -r "$file" ) ]] || die "cannot read graph input: $file"
  done

  [[ -z "$OUTPUT" || ( -e "$OUTPUT" && ! -f "$OUTPUT" ) || -w "$(dirname -- "$OUTPUT")" ]] || die "cannot write to the directory of --output: $OUTPUT"

  REDUCERS=$(decimal_option "$REDUCERS" 2147483647 --reducers)
  MAXITER=$(decimal_option "$MAXITER" 9223372036854775807 --maxIter)
  (( REDUCERS >= 1 && MAXITER >= 1 )) || die "--reducers and --maxIter must be at least 1"
  # The workers check the model values with the sequential rules; empty input makes this a pure check.
  "$HERE/mapper" init "$SEED" "$PREV" < /dev/null || exit 2
  "$HERE/reducer" 0 "$SEED" "$BETA" "$K" "$GAMMA" 0 1 < /dev/null || exit 2
  SEED=$(decimal_option "$SEED" 18446744073709551615 --seed)

  if [[ -n "$NODES" ]]; then
    NODES=$(decimal_option "$NODES" 2147483647 --nodes)
    (( NODES >= 1 )) || die "--nodes must be at least 1"
  fi
  if [[ -n "$BENCHMARK" ]]; then
    [[ "$MODE" == local || -n "$NODES" ]] || die "--benchmark-csv on a cluster needs --nodes (the compute node count)"
    (( REDUCERS % ${NODES:-1} == 0 )) ||
      die "--benchmark-csv records tasks per node, so --reducers must be a multiple of --nodes"
    check_benchmark
  fi
}

benchmark_error() { die "benchmark CSV '$BENCHMARK' $*"; }

# An existing benchmark file must be empty or have the expected header and a complete final row.
validate_benchmark() {
  [[ -s "$BENCHMARK" ]] || return 0
  [[ "$(head -n 1 -- "$BENCHMARK")" == "$BENCHMARK_HEADER" && -z "$(tail -c 1 -- "$BENCHMARK")" ]] ||
    benchmark_error "has an incompatible header or incomplete final row."
}

# Checks before the run, without creating anything, that a row can be appended afterwards.
check_benchmark() {
  if [[ ! -e "$BENCHMARK" ]]; then
    [[ -w "$(dirname -- "$BENCHMARK")" ]] || benchmark_error "cannot be created."
    return 0
  fi
  [[ -f "$BENCHMARK" ]] || benchmark_error "must be a regular file."
  [[ -r "$BENCHMARK" && -w "$BENCHMARK" ]] || benchmark_error "is not readable and writable."
  validate_benchmark
}

# DISPOSABLE COURSE CLUSTER ONLY: starting it with the Program 3 helpers clears temporary data and reformats HDFS.
# Checks the worker list and helpers without touching anything. Sets WORKERS_FILE and NODE_COUNT.
check_course_cluster() {
  local workers=$1 helper launcher
  [[ -n "${HADOOP_HOME:-}" ]] || die "set HADOOP_HOME to the course installation"
  [[ "$workers" != */* && -n "$workers" ]] || die "expected a worker filename under HADOOP_HOME/etc/hadoop"
  WORKERS_FILE="$HADOOP_HOME/etc/hadoop/$workers"
  [[ -f "$WORKERS_FILE" && -s "$WORKERS_FILE" && -r "$WORKERS_FILE" ]] || die "cannot read worker list: $WORKERS_FILE"
  NODE_COUNT=$(grep -cvE '^[[:space:]]*(#|$)' "$WORKERS_FILE") || die "no workers listed in $WORKERS_FILE"
  CLUSTER_CLEANUP="$HADOOP_HOME/rm-hadoop-tmp-files.sh"
  CLUSTER_REFORMAT="$HADOOP_HOME/reformat.sh"
  CLUSTER_STOP="$HADOOP_HOME/sbin/stop-all.sh"
  if [[ ! -x "$CLUSTER_STOP" ]]; then CLUSTER_STOP=$(command -v stop-all.sh) || die "cannot find stop-all.sh"; fi
  for helper in "$CLUSTER_CLEANUP" "$CLUSTER_REFORMAT" "$CLUSTER_STOP"; do
    [[ -f "$helper" && -x "$helper" ]] || die "missing executable course helper: $helper"
  done
  for launcher in "${HADOOP:-hadoop}" "${HDFS:-hdfs}"; do
    command -v "$launcher" >/dev/null || die "cannot find launcher: $launcher"
  done
}

start_course_cluster() {
  log "Clearing course cluster data and reformatting HDFS using $WORKERS_FILE"
  "$CLUSTER_CLEANUP" "$WORKERS_FILE" >&2
  "$CLUSTER_REFORMAT" >&2
}

stop_course_cluster() { "$CLUSTER_STOP" >&2; }

# Finds the streaming jar from the environment or the Hadoop installation.
find_streaming_jar() {
  if [[ -n "${HADOOP_STREAMING_JAR:-}" ]]; then
    [[ -f "$HADOOP_STREAMING_JAR" && -r "$HADOOP_STREAMING_JAR" ]] || die "cannot read Streaming JAR: $HADOOP_STREAMING_JAR"
    STREAMING_JAR="$HADOOP_STREAMING_JAR"
    return
  fi
  local home="${HADOOP_HOME:-${HADOOP_PREFIX:-}}" jar
  for jar in "$home"/share/hadoop/tools/lib/hadoop-streaming-*.jar; do
    [[ -f "$jar" ]] && { STREAMING_JAR="$jar"; return; }
  done
  die "streaming jar not found; set HADOOP_STREAMING_JAR"
}

# Validates the selected input with the sequential readers and writes it as an adjacency file.
prepare_input() {
  local -a input
  if [[ -n "$ADJ" ]]; then
    input=(--adj "$ADJ")
  elif [[ -n "$WEIGHTED" ]]; then
    input=(--weighted "$WEIGHTED")
  else
    input=(--profiles "$PROFILES" --relationships "$RELATIONSHIPS")
  fi
  LOCAL_ADJ="$TMP/graph.adj"
  "$HERE/prepare_graph" "${input[@]}" > "$LOCAL_ADJ" 2> "$TMP/load" || { cat "$TMP/load" >&2; exit 1; }
  cat "$TMP/load" >&2
  read -r _ VERTICES _ CONTACTS _ < "$TMP/load"
}

now_ns() { date +%s%N; }
utc_now() { date -u +%Y-%m-%dT%H:%M:%S.%3NZ; }
as_ms() { awk -v ns="$1" 'BEGIN { printf "%.6f", ns / 1e6 }'; }

# Writes one trajectory row exactly as sequential_run does. Usage: write_row DAY S I R
write_row() {
  if (( LABELED )); then
    echo "Day: $1, Susceptible: $2, Infectious: $3, Removed: $4"
  else
    if (( $1 == -1 )); then echo "day,S,I,R"; fi
    echo "$1,$2,$3,$4"
  fi
}

# Runs the whole simulation, writing the trajectory to standard output.
# Sets INIT_NS, DAYS_NS and the FINAL_ values for the metrics.
simulate() {
  LABELED=0
  if [[ "$FORMAT" == labeled ]] || { [[ -z "$FORMAT" ]] && [[ -t 1 ]]; }; then LABELED=1; fi

  local job_start
  job_start=$(now_ns)
  run_initialization "$WORK/job-init"
  INIT_NS=$(( $(now_ns) - job_start ))
  DAYS_NS=0
  local population=$((COUNT_S + COUNT_I + COUNT_R))
  (( population > 0 )) || die "the graph has no vertices"
  local infectious="$COUNT_I"
  write_row -1 "$COUNT_S" "$COUNT_I" "$COUNT_R"

  local current="$WORK/job-init" day output
  for (( day = 0; day < MAXITER; day++ )); do
    output="$WORK/job-day-$day"
    job_start=$(now_ns)
    run_day "$day" "$current" "$output" "$infectious" "$population"
    DAYS_NS=$(( DAYS_NS + $(now_ns) - job_start ))
    (( COUNT_S + COUNT_I + COUNT_R == population )) ||
      die "day $day: S + I + R = $((COUNT_S + COUNT_I + COUNT_R)), expected $population"
    write_row "$day" "$COUNT_S" "$COUNT_I" "$COUNT_R"
    FINAL_DAY=$day FINAL_S=$COUNT_S FINAL_I=$COUNT_I FINAL_R=$COUNT_R

    # The input of a successful job is no longer needed.
    discard "$current"
    current="$output"
    infectious="$COUNT_I"
    if (( infectious == 0 )); then
      break
    fi
  done
  if [[ "$WORK" != "$TMP" ]]; then log "Final vertex records: $current"; fi
}

# Quotes a CSV field the way sequential_run does.
csv_quote() { printf '"%s"' "${1//\"/\"\"}"; }

# Appends this run's row, holding a lock across the header check and the write.
# Usage: append_benchmark START_UTC END_UTC LOAD_NS TOTAL_NS
append_benchmark() {
  local format path relationships="" reason=max_iterations row beta k gamma prev
  if [[ -n "$ADJ" ]]; then format=adj path=$ADJ
  elif [[ -n "$WEIGHTED" ]]; then format=weighted path=$WEIGHTED
  else format=profiles_relationships path=$PROFILES relationships=$RELATIONSHIPS
  fi
  if (( FINAL_I == 0 )); then reason=extinction; fi
  beta=$("$HERE/mapper" number "$BETA")
  k=$("$HERE/mapper" number "$K")
  gamma=$("$HERE/mapper" number "$GAMMA")
  prev=$("$HERE/mapper" number "$PREV")
  # One process per node, as in MASS; the reducers sharing a node stand in for its threads.
  local nodes=${NODES:-1}
  row="hadoop,$MODE,$nodes,$nodes,$((REDUCERS / nodes)),$format,$(csv_quote "$path"),$(csv_quote "$relationships")"
  row+=",$VERTICES,$CONTACTS,$beta,$k,$gamma,$prev,$SEED,$MAXITER,$1,$2"
  row+=",$(as_ms "$3"),$(as_ms "$(($4 - $3))"),$(as_ms "$4")"
  row+=",$((FINAL_DAY + 1)),$FINAL_DAY,$FINAL_S,$FINAL_I,$FINAL_R,$reason"
  (
    flock 9
    validate_benchmark
    if [[ ! -s "$BENCHMARK" ]]; then echo "$BENCHMARK_HEADER" >&9; fi
    echo "$row" >&9
  ) 9>> "$BENCHMARK"
}

# A failed or interrupted run removes its partial output and the working directory it created.
cleanup() {
  if (( ! SUCCEEDED )) && [[ -n "$CREATED_WORK" ]]; then discard "$CREATED_WORK"; fi
  if [[ -n "$PARTIAL" ]]; then rm -f -- "$PARTIAL"; fi
  rm -rf -- "$TMP"
}

# Backends supply stage_graph (which sets CREATED_WORK), run_initialization, run_day and discard.
run_simulation() {
  TMP=$(mktemp -d)
  SUCCEEDED=0 CREATED_WORK="" PARTIAL=""
  trap cleanup EXIT
  local start loaded staged end start_utc end_utc
  start_utc=$(utc_now)
  log "[METRIC] Start time = $start_utc"
  start=$(now_ns)
  prepare_input
  loaded=$(now_ns)
  stage_graph
  staged=$(now_ns)
  if [[ -z "$OUTPUT" ]]; then
    simulate
  elif [[ -e "$OUTPUT" && ! -f "$OUTPUT" ]]; then
    simulate > "$OUTPUT"  # a device or pipe cannot be replaced by renaming
  else
    PARTIAL="$OUTPUT.partial.$$"
    simulate > "$PARTIAL"
    mv -- "$PARTIAL" "$OUTPUT"
  fi
  end=$(now_ns)
  end_utc=$(utc_now)
  SUCCEEDED=1
  log "[METRIC] End time = $end_utc"
  log "[METRIC] Elapsed time = $(as_ms $((end - start))) ms"
  # Where Hadoop spends that time.
  log "[METRIC] Preparation time = $(as_ms $((loaded - start))) ms"
  log "[METRIC] Staging time = $(as_ms $((staged - loaded))) ms"
  log "[METRIC] Initialization job time = $(as_ms "$INIT_NS") ms"
  log "[METRIC] Daily jobs time = $(as_ms "$DAYS_NS") ms"
  log "[METRIC] Average daily job time = $(as_ms $((DAYS_NS / (FINAL_DAY + 1)))) ms"
  if [[ -n "$BENCHMARK" ]]; then
    append_benchmark "$start_utc" "$end_utc" "$((staged - start))" "$((end - start))"
  fi
}
