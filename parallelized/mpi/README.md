# MPI

`sir_mpi` runs the graph SIR model with MPI. Its output is the same as the sequential results for any number of ranks.

## How it works

- **Split:** every rank reads the whole graph, but only updates its own block of vertices. Rank `r` owns vertices `r * N / size` up to `(r + 1) * N / size - 1`.
- **State:** every rank keeps the state of all `N` vertices (1 byte each), so it can count a vertex's infectious neighbors without sending messages.
- **Start states:** every rank sets up every vertex's start state with the shared seeded draw, so nothing needs to be sent.
- **Each day (one superstep):**
  1. Compute the infection rate `beta / (1 + K * I/N)` from the previous day's global counts.
  2. Update this rank's vertices using the states from the start of the day, and keep a list of the ones that changed.
  3. Send the changed vertices to all ranks with `MPI_Allgather` (how many) and `MPI_Allgatherv` (which ones), and apply them. A vertex changes at most twice in a whole run, so not much data is sent.
  4. Add up the counts with `MPI_Allreduce`. Rank 0 prints the day. All ranks get the same counts, so they all stop on the same day.

The graph reader, draws and update rules come from `sequential/`.

## Build and check (lab machines)

```sh
cd parallelized/mpi
make                     # mpic++ -std=c++17 -O2 -ffp-contract=off
./prepare.sh             # once: makes data/synthetic/N/N.adj and checks the manifest hashes
CSSmpdboot -n 4 -v       # start the MPI ring (~/mpd.hosts lists the 3 other machines)
./test.sh                # graph and 5000 with 1, 2 and 4 ranks: every line should say PASS
```

`prepare.sh` uses the Hadoop folder's `prepare_graph` to turn the raw synthetic files from `./quickstart.sh` into the same `.adj` files the sequential and Hadoop benchmarks use. Pokec's `pokec.adj` comes from `./quickstart.sh`.

## Run once

```sh
./run.sh 8 500000 > ../../build/mpi-500000.csv
./run.sh 8 pokec 0.05 10 0.1 0.01 12345 1000      # beta K gamma prev seed maxIter (these are the defaults)
```

Datasets are `graph`, `5000`, `500000`, `5000000` and `pokec`. Rank 0 prints each rank's block and machine, then these times on stderr:

| Metric | Meaning |
| --- | --- |
| `Elapsed time` | Loading plus simulation |
| `Loading time` | Until the slowest rank has read the graph |
| `Simulation time` | From setting up the start states to the last day |
| `Compute time (slowest rank)` | Updating the rank's own vertices |
| `Communication time (slowest rank)` | Time in `Allgather`, `Allgatherv` and `Allreduce`, including waiting for slower ranks |

## Benchmark

```sh
NPS=8 TRIALS=3 ./benchmark.sh            # all five datasets, 8 ranks, 3 trials each
NPS="4 8" TRIALS=1 ./benchmark.sh pokec  # or only some datasets and rank counts
mpdallexit
```

Every trial is compared with the sequential results first, and the script stops if one is different. Results are added to `results/`: `trials.csv` (one row per trial), `benchmark_medians.csv` (the median trial for each dataset and rank count) and `benchmark.log`.

With `mpd`, ranks go round robin over the machines in the ring, so 8 ranks on 4 machines run 2 per machine. That matches the MASS and Hadoop setup of 4 nodes with 2 workers each.

If the lab compiler is GCC 8, also link the filesystem library: `make LDLIBS=-lstdc++fs`.
