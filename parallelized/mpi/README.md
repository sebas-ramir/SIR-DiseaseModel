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

Every trial is compared with the sequential results first, and the script stops if one is different. Results are added to `results/`: `trials.csv` (one row per trial), `benchmark_medians.csv` (the median trial for each dataset, host count and rank count) and `benchmark.log`.

With `mpd`, ranks go round robin over the hosts in the ring, so 8 ranks on 4 hosts run 2 per host.

## Scaling (1 to 6 hosts)

```sh
mv results results-old      # optional: start with an empty results/
./scaling.sh                # 5000, 500000 and pokec; 1 to 6 hosts; 1 and 2 ranks per host; 3 trials
HOSTS="2 3" ./scaling.sh    # or only some host counts (new trials are added to results/)
```

For each host count H, `scaling.sh` writes the first H − 1 of cssmpi5, 7, 9, 11 and 12 to `~/mpd.hosts`, restarts the ring on cssmpi3 and waits until `mpdtrace` shows exactly H hosts. It then runs `benchmark.sh` with `NPS="H 2H"`, which is 1 and 2 ranks per host. Your `~/mpd.hosts` is saved first and put back at the end. `scaling_table.sh` turns `benchmark_medians.csv` into `results/scaling_table.csv`: load, simulation and total time in seconds for each dataset, host count and ranks per host, with speedups over 1 host running 1 rank.

## Results

[`results/`](results/) holds the scaling run from Dec 13, 2026 on cssmpi3, 5, 7, 9, 11 and 12. Every trial matched the sequential output byte for byte.

| File | Contents |
| --- | --- |
| [`trials.csv`](results/trials.csv) | Every trial: dataset, ranks, hosts, trial, and total, load, simulation, compute and communication time (ms) |
| [`benchmark_medians.csv`](results/benchmark_medians.csv) | The median trial (by total time) for each dataset, host count and rank count |
| [`scaling_table.csv`](results/scaling_table.csv) | Times in seconds and speedups over 1 host with 1 rank |

Simulation time with speedup over 1 host and 1 rank (median of 3 trials):

| Hosts | Pokec, 1 rank per host | Pokec, 2 ranks per host | 500K, 1 rank per host | 500K, 2 ranks per host | 5K, 1 rank per host | 5K, 2 ranks per host |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | 4.703 s (1.00×) | 2.885 s (1.63×) | 0.778 s (1.00×) | 0.393 s (1.98×) | 0.005 s (1.00×) | 0.003 s (1.68×) |
| 2 | 2.761 s (1.70×) | 1.567 s (3.00×) | 0.489 s (1.59×) | 0.235 s (3.31×) | 0.133 s (0.04×) | 0.125 s (0.04×) |
| 3 | 2.015 s (2.33×) | 1.167 s (4.03×) | 0.510 s (1.53×) | 0.262 s (2.97×) | 0.221 s (0.02×) | 0.301 s (0.02×) |
| 4 | 1.570 s (3.00×) | 0.920 s (5.11×) | 0.446 s (1.75×) | 0.194 s (4.01×) | 0.248 s (0.02×) | 0.261 s (0.02×) |
| 5 | 1.328 s (3.54×) | 0.854 s (5.51×) | 0.266 s (2.93×) | 0.226 s (3.45×) | 0.171 s (0.03×) | 0.243 s (0.02×) |
| 6 | 1.182 s (3.98×) | 0.797 s (5.90×) | 0.474 s (1.64×) | 0.309 s (2.52×) | 0.362 s (0.01×) | 0.486 s (0.01×) |

Loading takes 14.3 to 16.8 s on Pokec and 5.6 to 6.3 s on 500K in every configuration, because every rank reads the whole file. So total time improves by at most 1.20× on Pokec.

If the lab compiler is GCC 8, also link the filesystem library: `make LDLIBS=-lstdc++fs`.
