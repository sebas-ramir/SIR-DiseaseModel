#!/usr/bin/env bash
# DISPOSABLE COURSE CLUSTER ONLY: the course helpers clear temporary data and reformat HDFS.
# Usage: ./all.sh WORKERS DATASET [run.sh options]
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$HERE/common.sh"

(( $# >= 2 )) || die "usage: all.sh WORKERS DATASET [options] (reformats HDFS)"
workers=$1
shift
check_course_cluster "$workers"

# Reject bad options or missing datasets before touching the cluster.
MODE=cluster
parse_options "$@"
# The worker list gives the compute node count for the benchmark row, unless --nodes was given.
node_option=()
if [[ -z "$NODES" ]]; then
  NODES=$NODE_COUNT
  node_option=(--nodes "$NODES")
fi
validate_options
find_streaming_jar
start_course_cluster
trap stop_course_cluster EXIT
"$HERE/run.sh" "$@" "${node_option[@]}"
