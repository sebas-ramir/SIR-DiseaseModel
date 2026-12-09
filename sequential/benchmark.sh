#!/usr/bin/env bash
# The no-argument C++ runner starts this script with the suite lock held.
set -euo pipefail
export LC_ALL=C
runner=${1:?expected the compiled sequential runner}
results=sequential/results
manifest=$results/manifest.json
datasets=(graph 5000 500000 5000000 pokec)
summaries=(benchmarks.csv benchmark_medians.csv)
host=$(hostname)
# Keep the hostname a single CSV field, including on hosts with unusual names.
csv_host=\"${host//\"/\"\"}\"

die() { echo "error: $*" >&2; exit 1; }

# Read a scalar from a named object in the checked-in, line-oriented manifest.
manifest_value() {
    awk -v section="\"$1\":" -v key="\"$2\":" '
        $1 == section && $2 == "{" { indent = index($0, $1); active = 1; next }
        active && index($0, $1) <= indent { active = 0 }
        active && $1 == key {
            value = $2; sub(/,$/, "", value); gsub(/"/, "", value)
            print value; found = 1; exit
        }
        END { if (!found) exit 1 }
    ' "$manifest" || die "missing $2 in manifest section $1"
}

verify_hash() {
    local actual
    actual=$("${sha[@]}" "$1") || die "cannot checksum $1"
    [[ ${actual%% *} == "$2" && -n $2 ]] || die "checksum mismatch for $1"
}

graph_input() {
    case $1 in
        graph) input=(--weighted data/synthetic/graph/graph.txt) ;;
        pokec) input=(--adj data/pokec/pokec.adj) ;;
        *) input=(--profiles "data/synthetic/${1}/${1}_profiles.txt"
                  --relationships "data/synthetic/${1}/${1}_relationships.txt") ;;
    esac
}

if command -v sha256sum >/dev/null; then sha=(sha256sum); else sha=(shasum -a 256); fi
# Recover a checkout interrupted by the former directory-swap publisher.
if [[ ! -d $results && -d sequential/.results.previous ]]; then
    mv sequential/.results.previous "$results"
fi
work=$(mktemp -d "$results/.benchmark.XXXXXXXX")
previous="$results/.previous-benchmark"
restore_summaries() {
    [[ -d $previous ]] || return 0
    local name
    for name in "${summaries[@]}"; do
        if [[ -e $previous/$name || -L $previous/$name ]]; then
            cp -pP "$previous/$name" "$work/restore" && mv -f "$work/restore" "$results/$name" || return 1
        else
            rm -f "$results/$name" || return 1
        fi
    done
    mv "$previous" "$work/restored"
}
cleanup() {
    restore_summaries || { echo "error: previous timings retained in $previous" >&2; exit 1; }
    rm -rf "$work"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
restore_summaries
# A second rollback in this invocation needs a fresh destination.
rm -rf "$work/restored"

params=()
for key in beta K gamma prev seed maxIter; do
    value=$(manifest_value parameters "$key")
    params+=("--$key=$value")
done
echo "Checking benchmark inputs and reference trajectories on $host" >&2
for dataset in "${datasets[@]}"; do
    graph_input "$dataset"
    for ((i=1; i<${#input[@]}; i+=2)); do
        verify_hash "${input[i]}" "$(manifest_value "$dataset" "${input[i]}")"
    done
    verify_hash "$results/$dataset.csv" "$(manifest_value "$dataset" trajectory_sha256)"
done

echo 'dataset,hostname,trials,median_trial,median_total_ms' > "$work/benchmark_medians.csv"
for dataset in "${datasets[@]}"; do
    graph_input "$dataset"
    vertices=$(manifest_value "$dataset" vertices)
    contacts=$(manifest_value "$dataset" undirected_contacts)
    times="$work/$dataset.times"
    for trial in 1 2 3; do
        echo "$dataset  trial $trial/3 on $host" >&2
        metrics="$work/$dataset-$trial.csv"
        "$runner" graph "${input[@]}" "${params[@]}" --format csv --benchmark-csv "$metrics" > "$work/trajectory.csv"
        cmp -s "$work/trajectory.csv" "$results/$dataset.csv" || die "$dataset trial $trial differs from its verified trajectory"

        # Suite paths are fixed and comma-free. Preserve the complete original CSV row.
        {
            IFS= read -r header && IFS= read -r row || die "incomplete trial metrics"
            if IFS= read -r extra; then die "unexpected extra trial metrics"; fi
        } < "$metrics"
        if [[ ! -e $work/benchmarks.csv ]]; then
            printf 'dataset,trial,hostname,%s\n' "$header" > "$work/benchmarks.csv"
        fi
        printf '%s,%s,%s,%s\n' "$dataset" "$trial" "$csv_host" "$row" >> "$work/benchmarks.csv"
        elapsed=$(awk -F, -v v="$vertices" -v c="$contacts" '
            NR == 1 { for (i=1; i<=NF; ++i) col[$i] = i }
            NR == 2 && $(col["vertices"]) == v && $(col["undirected_contacts"]) == c &&
                $(col["total_ms"]) ~ /^[0-9]+[.][0-9]+$/ { print $(col["total_ms"]); ok = 1 }
            END { if (!ok) exit 1 }
        ' "$metrics") || die "invalid timing or graph counts for $dataset trial $trial"
        printf '%s %s\n' "$elapsed" "$trial" >> "$times"
    done
    middle=$(sort -k1,1n -k2,2n "$times" | sed -n '2p')
    read -r elapsed trial <<< "$middle"
    printf '%s,%s,3,%s,%s\n' "$dataset" "$csv_host" "$trial" "$elapsed" >> "$work/benchmark_medians.csv"
    echo "[METRIC] $dataset median elapsed time = $elapsed ms" >&2
done

# All five trajectories already match byte for byte. Publish only the new timings.
mkdir "$work/backup"
for name in "${summaries[@]}"; do
    [[ ! -d $results/$name ]] || die "$results/$name is a directory"
    if [[ -e $results/$name || -L $results/$name ]]; then
        cp -pP "$results/$name" "$work/backup/$name"
    fi
done
mv "$work/backup" "$previous"
for name in "${summaries[@]}"; do
    mv -f "$work/$name" "$results/$name"
done
mv "$previous" "$work/committed"
echo "Saved 15 trials and 5 median elapsed times in $results/" >&2
