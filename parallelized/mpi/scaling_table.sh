#!/usr/bin/env bash
# Turns results/benchmark_medians.csv into one row per dataset, machine count and ranks per machine,
# with times in seconds and speedups over the 1-machine, 1-rank run (simulation and total).
# Writes results/scaling_table.csv and prints it as a table.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
IN="$HERE/results/benchmark_medians.csv"
OUT="$HERE/results/scaling_table.csv"
awk -F, '
  NR == 1 { next }
  { d = $1; r = $2; h = $3
    key[++n] = d "," h "," r; load[n] = $6 / 1000; sim[n] = $7 / 1000; tot[n] = $5 / 1000
    if (r == 1 && h == 1) { bsim[d] = sim[n]; btot[d] = tot[n] } }
  END {
    print "dataset,machines,ranks_per_machine,ranks,load_s,simulation_s,total_s,simulation_speedup,total_speedup"
    for (i = 1; i <= n; i++) {
      split(key[i], k, ","); d = k[1]; h = k[2]; r = k[3]
      ss = (d in bsim) ? sprintf("%.2f", bsim[d] / sim[i]) : ""
      ts = (d in btot) ? sprintf("%.2f", btot[d] / tot[i]) : ""
      printf "%s,%d,%d,%d,%.3f,%.3f,%.3f,%s,%s\n", d, h, r / h, r, load[i], sim[i], tot[i], ss, ts
    }
  }' "$IN" > "$OUT"
column -s, -t < "$OUT" 2>/dev/null || cat "$OUT"
