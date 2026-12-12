#!/bin/bash
# benchmark.sh - run run_sir.sh for every graph x machine count x thread count.
# Usage: export MASS_PASS=...; ./benchmark.sh      
# Results: ./bench_results.csv

# Directory to the data folder
DATA="$HOME/css534/SIR-DiseaseModel/data"
# Paths from DATA to each graph file
GRAPHS="$DATA/synthetic/5000_relationships.txt $DATA/synthetic/500000_relationships.txt $DATA/pokec/soc-pokec-relationships.txt"
# Process counts to benchmark
NPROCS="1 2 3 4 5 6"
# Thread counts to benchmark
NTHRS="1 2"
# Path to the bash script for cleaning up MASS processes
KILL=./killMProcess.sh   # change if your script is spelled differently
# Path to the benchmark results (vertices, load time (ms), execution time (ms))
OUT=bench_results.csv
# Just a temp file so that we dont get a bunch of daily-state logs for each test
TMP=bench_tmp.csv

# Set up the header line for the CSV
echo "graph,nproc,nthr,vertices,load_ms,exec_ms" > "$OUT"
# Run the benchmark
for g in $GRAPHS; do
  for n in $NPROCS; do
    for t in $NTHRS; do
      # Clear out any left over mprocess
      $KILL > /dev/null 2>&1
      sleep 5

      # Remove the temp file
      rm -f "$TMP"

      # Run the run script, save the terminal output to `log`
      log=$(NPROC=$n NTHR=$t ./run_sir.sh "$g" 0.05 10 0.10 0.01 12345 1000 "$TMP" 2>&1)
      # Fetch the load time, execution time, and loaded vertex count from the log output
      load=$(echo "$log" | grep -o 'Loading time: [0-9.]*'   | awk '{print $3}')
      exec=$(echo "$log" | grep -o 'Execution time: [0-9.]*' | awk '{print $3}')
      verts=$(echo "$log" | grep -o 'Graph loaded: [0-9]*' | awk '{print $3}')
      
      # Send the output to a log, if we have an issue we need to print a notification on the terminal for the run
      echo "$log" > "bench_last.log"
      if [ -z "$load" ] || [ -z "$exec" ]; then
        echo "  RUN FAILED - last lines of output (full log: bench_last.log):"
        echo "$log" | tail -8 | sed 's/^/    /'
      fi

      # If nothing has a problem, then log the metrics to te results file.
      echo "$(basename "$g"),$n,$t,$verts,$load,$exec" | tee -a "$OUT"
    done
  done
done
