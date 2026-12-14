#!/bin/bash
#
# run_all_tests.sh - run the Pregel+ SIR app on every dataset and machine configuration,
# check each run against the sequential baseline, and save the timings in results/.
#
# Configurations: 1 to 6 machines x 1 or 2 processes per machine = 12 per dataset,
# each run $RUNS times (3 by default).
#
# Run from parallelized/pregel+ after "make":
#     ./run_all_tests.sh
#
# Output:
#     results/timings.csv                           one row per run (new runs are appended)
#     results/medians.csv                           one row per configuration: median of its runs
#     results/logs/<dataset>-<m>m-<p>p-run<r>.log   the full output of each run

set -u    # a misspelled variable name is an error instead of silently being empty

# ---- Settings ---------------------------------------------------------------------------

DATASETS=${DATASETS:-"5000 500000 pokec"}
MACHINE_COUNTS=${MACHINE_COUNTS:-"1 2 3 4 5 6"}
PROCS_PER_MACHINE=${PROCS_PER_MACHINE:-"1 2"}
RUNS=${RUNS:-3}                  # how many times to repeat each configuration

HOSTS=(cssmpi1.uwb.edu cssmpi2.uwb.edu cssmpi3.uwb.edu cssmpi4.uwb.edu cssmpi5.uwb.edu cssmpi6.uwb.edu)

HDFS_INPUT=/user/kgavri/input    # must match the input path in run.cpp

REPO=$(cd ../.. && pwd)          # $( ) runs a command and gives back its output
RESULTS=results
CSV=$RESULTS/timings.csv
MEDIANS=$RESULTS/medians.csv
CSV_HEADER="dataset,machines,procs_per_machine,workers,run,load_s,compute_s,total_s,result"
MEDIANS_HEADER="dataset,machines,procs_per_machine,workers,runs,median_load_s,median_compute_s,median_total_s,matches"
MACHINEFILE=$RESULTS/machinefile.txt

# ---- Helper functions -------------------------------------------------------------------
# Inside a function, $1, $2, ... are the arguments it was called with.

# Prints the path of the local adjacency file for a dataset name.
graph_file() {
    if [ "$1" = "pokec" ]; then
        # Made with graphconvert.cpp -d from soc-pokec-relationships.txt after adding the
        # reverse of every edge, sorting, and removing duplicates; then the degree column
        # was removed with: sed 's/\t[0-9]* /\t/' pokec_adj.txt > pokec_adj_nodeg.txt
        echo "$REPO/data/pokec/pokec_adj_nodeg.txt"
    else
        echo "$REPO/data/synthetic/$1.adj"
    fi
}

# Prints the path of the sequential baseline for a dataset name.
baseline_file() {
    echo "$REPO/sequential/results/$1.csv"
}

# Uploads one graph file with Pregel+'s put(), replacing the old HDFS input.
# put() stores the graph as 8 MB files (part_0, part_1, ...). Pregel+ gives each worker
# whole files, so the number of files limits how many workers share the loading.
upload_graph() {
    local graph=$1                     # "local" keeps the variable inside this function
    echo "Uploading $(basename "$graph") with Pregel+ put()..."
    ./put "$graph" "$HDFS_INPUT" || return 1
    # "hdfs dfs -ls" prints a "Found N items" line, then one line per file; count the files.
    local files
    files=$(hdfs dfs -ls "$HDFS_INPUT" | grep -c 'part_')
    echo "Stored as $files file(s) in HDFS"
}

# Writes a machine file that uses the first $1 hosts with $2 processes on each.
write_machinefile() {
    local machines=$1 per=$2 i
    : > "$MACHINEFILE"                 # ":" does nothing; "> file" empties the file
    for (( i = 0; i < machines; i++ )); do
        echo "${HOSTS[$i]}:$per" >> "$MACHINEFILE"    # ">>" appends a line
    done
}

# Prints the seconds from the first log line containing $2, e.g. "Load Time : 0.18 seconds",
# or NA if there is no such line. $(NF-1) in awk is the second-to-last word.
seconds() {
    local value
    value=$(grep "$2" "$1" | head -n 1 | awk '{print $(NF-1)}')
    echo "${value:-NA}"
}

# Prints $1 + $2, or NA if either is NA. Bash only does whole-number arithmetic, so awk does it.
add_seconds() {
    if [ "$1" = NA ] || [ "$2" = NA ]; then
        echo NA
    else
        awk -v a="$1" -v b="$2" 'BEGIN { printf "%.6f\n", a + b }'
    fi
}

# Prints the median of its arguments rounded to 3 decimal places, or NA if any argument is
# NA (a run failed). "$@" means all the arguments; sort -g sorts them as numbers.
median() {
    local value
    for value in "$@"; do
        if [ "$value" = NA ]; then
            echo NA
            return
        fi
    done
    # One value per line, sorted; awk keeps them in an array and prints the middle one
    # (or the average of the two middle ones when there is an even number of runs).
    printf '%s\n' "$@" | sort -g | awk '
        { v[NR] = $1 }
        END {
            if (NR % 2 == 1) printf "%.3f\n", v[(NR + 1) / 2]
            else printf "%.3f\n", (v[NR / 2] + v[NR / 2 + 1]) / 2
        }'
}

# Creates CSV file $1 with header $2, or stops if it exists with a different header
# (for example, results left over from an older version of this script).
start_csv() {
    if [ ! -f "$1" ]; then
        echo "$2" > "$1"
    elif [ "$(head -n 1 "$1")" != "$2" ]; then
        echo "error: $1 has different columns; move the old results folder aside first" >&2
        exit 1
    fi
}

# Prints MATCH if the "day" lines of log $1 equal the baseline of dataset $2, otherwise DIFF.
check_baseline() {
    # <( ) lets a command's output be used as if it were a file.
    if grep '^day ' "$1" | sed 's/^day //' | cmp -s - <(tail -n +2 "$(baseline_file "$2")"); then
        echo MATCH
    else
        echo DIFF
    fi
}

# ---- Checks before starting -------------------------------------------------------------

for program in ./run ./put; do
    if [ ! -x "$program" ]; then
        echo "error: $program not found; build it with make first" >&2    # >&2 prints to stderr
        exit 1
    fi
done
for dataset in $DATASETS; do
    for file in "$(graph_file "$dataset")" "$(baseline_file "$dataset")"; do
        if [ ! -f "$file" ]; then
            echo "error: $file not found" >&2
            exit 1
        fi
    done
done

max_machines=0
for machines in $MACHINE_COUNTS; do
    if (( machines > max_machines )); then max_machines=$machines; fi
done

mkdir -p "$RESULTS/logs"
start_csv "$CSV" "$CSV_HEADER"
start_csv "$MEDIANS" "$MEDIANS_HEADER"

# ---- Start MPI once for all runs --------------------------------------------------------

mpdallexit > /dev/null 2>&1           # stop any MPI ring left over from earlier
CSSmpdboot
# trap: run mpdallexit when the script ends, including when you stop it with Ctrl+C.
trap 'mpdallexit > /dev/null 2>&1' EXIT

ring_size=$(mpdtrace | wc -l)
if (( ring_size < max_machines )); then
    echo "error: only $ring_size machines joined the MPI ring, need $max_machines." >&2
    echo "Run the script again; CSSmpdboot sometimes misses a machine." >&2
    exit 1
fi

# ---- Run every configuration ------------------------------------------------------------

for dataset in $DATASETS; do
    if ! upload_graph "$(graph_file "$dataset")"; then
        echo "error: upload failed, skipping $dataset" >&2
        continue                       # go on with the next dataset
    fi

    for machines in $MACHINE_COUNTS; do
        for per in $PROCS_PER_MACHINE; do
            workers=$(( machines * per ))                 # $(( )) does arithmetic
            write_machinefile "$machines" "$per"
            echo "[$(date +%H:%M:%S)] $dataset: $machines machine(s) x $per = $workers workers"

            # Arrays that collect this configuration's times, one entry per run.
            loads=() computes=() totals=()
            matches=0

            for (( run = 1; run <= RUNS; run++ )); do
                log="$RESULTS/logs/$dataset-${machines}m-${per}p-run$run.log"
                # "< /dev/null" gives mpiexec an empty input. Without it, a run in the background
                # (nohup ... &) prints "stdin problem" warnings into the middle of the output.
                if mpiexec -machinefile "$MACHINEFILE" -n "$workers" ./run < /dev/null > "$log" 2>&1; then
                    result=$(check_baseline "$log" "$dataset")
                else
                    result=FAILED
                fi
                load=$(seconds "$log" "Load Time")
                compute=$(seconds "$log" "Total Computational Time")
                total=$(add_seconds "$load" "$compute")

                loads+=("$load")                     # += ( ) adds an entry to an array
                computes+=("$compute")
                totals+=("$total")
                if [ "$result" = MATCH ]; then matches=$(( matches + 1 )); fi

                echo "$dataset,$machines,$per,$workers,$run,$load,$compute,$total,$result" >> "$CSV"
                echo "    run $run: load ${load}s, compute ${compute}s, total ${total}s, $result"
            done

            # "${loads[@]}" passes every entry of the array as a separate argument.
            med_load=$(median "${loads[@]}")
            med_compute=$(median "${computes[@]}")
            med_total=$(median "${totals[@]}")
            echo "$dataset,$machines,$per,$workers,$RUNS,$med_load,$med_compute,$med_total,$matches/$RUNS" >> "$MEDIANS"
            echo "    median: load ${med_load}s, compute ${med_compute}s, total ${med_total}s, $matches/$RUNS matched"
        done
    done
done

echo "Done. Every run is in $CSV; the medians are in $MEDIANS"
