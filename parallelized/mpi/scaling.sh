#!/usr/bin/env bash
# Runs the MPI benchmark on 1 to 6 machines, with 1 and with 2 ranks per machine.
# For each machine count H it rebuilds the mpd ring with exactly H machines (this one plus the first
# H-1 of OTHERS), checks the ring size, then runs benchmark.sh with NPS="H 2H".
# mpd places ranks round robin over the ring, so np=H is 1 rank per machine and np=2H is 2 per machine.
# Usage: ./scaling.sh [DATASET ...]          (default: 5000 500000 pokec)
#        HOSTS="1 2 3 4 5 6" TRIALS=3 ./scaling.sh
# Run it from cssmpi3. Your ~/mpd.hosts is saved first and put back at the end.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OTHERS=(cssmpi5.uwb.edu cssmpi7.uwb.edu cssmpi9.uwb.edu cssmpi11.uwb.edu cssmpi12.uwb.edu)
HOSTS="${HOSTS:-1 2 3 4 5 6}"
TRIALS="${TRIALS:-3}"
DATASETS=("$@")
(( $# )) || DATASETS=(5000 500000 pokec)

SAVED="$HOME/mpd.hosts.before-scaling"
[[ -f "$HOME/mpd.hosts" && ! -f "$SAVED" ]] && cp "$HOME/mpd.hosts" "$SAVED"
restore() {
  mpdallexit > /dev/null 2>&1 || true
  if [[ -f "$SAVED" ]]; then mv "$SAVED" "$HOME/mpd.hosts"; fi
}
trap restore EXIT

for h in $HOSTS; do
  echo "=== $h machine(s): ranks $h and $((2 * h)) ==="
  mpdallexit > /dev/null 2>&1 || true
  : > "$HOME/mpd.hosts"
  for (( i = 0; i < h - 1; i++ )); do echo "${OTHERS[$i]}" >> "$HOME/mpd.hosts"; done
  CSSmpdboot -n "$h" -v || { echo "CSSmpdboot failed, starting a single local mpd"; mpd --daemon; sleep 2; }
  # CSSmpdboot returns before the other machines have joined, so wait up to 60 s for them
  ring=0
  for (( wait = 0; wait < 30; wait++ )); do
    ring=$(mpdtrace 2> /dev/null | wc -l)
    [[ "$ring" == "$h" ]] && break
    sleep 2
  done
  if [[ "$ring" != "$h" ]]; then
    echo "error: the mpd ring has $ring machines, expected $h (check that every host in ~/mpd.hosts is up)" >&2
    exit 1
  fi
  mpdtrace -l
  NPS="$h $((2 * h))" TRIALS="$TRIALS" "$HERE/benchmark.sh" "${DATASETS[@]}"
done
"$HERE/scaling_table.sh"
