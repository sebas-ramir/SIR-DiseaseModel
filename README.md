<div align="center">
 <h1>SIR-DiseaseModel<br/>Graph-Based SIR Epidemic Simulation</h1>
 <img alt="License: MIT" src="https://img.shields.io/badge/License-MIT-brightgreen?style=normal"/>
 <img alt="C++17" src="https://img.shields.io/badge/C%2B%2B-17-00599C?style=normal&logo=cplusplus&logoColor=white"/>
 <img alt="Status" src="https://img.shields.io/badge/status-in%20development-orange?style=normal"/>
</div>
<br/>

CSS534 Team 5 uses a C++17 **SIR (Susceptible-Infectious-Removed) epidemic simulation** as the reference for comparing implementations in **MPI**, **Hadoop Streaming**, **Pregel+**, and **MASS C++**. In the graph model, the fraction of the population that is infectious can reduce transmission per contact. Each infectious individual has the same recovery probability γ each day. Each superstep uses the states at the start of the day and applies all transitions together. Every graph implementation should produce the same trajectory for the same graph, parameters, and seed.

## Table of Contents
- [Model State](#model-state)
- [Parameters](#parameters)
- [Termination and Output](#termination-and-output)
- [Graph-Based Model](#graph-based-model)
  - [Graph runner options](#graph-runner-options)
  - [Deterministic draws](#deterministic-draws)
  - [Definitions](#definitions)
- [Visualizer Idea](#visualizer-idea)
- [Quickstart Guide](#quickstart-guide)
  - [1. Clone the repository](#1-clone-the-repository)
  - [2. Run the quickstart script](#2-run-the-quickstart-script)
  - [3. Run a single graph](#3-run-a-single-graph)
  - [4. Run the sequential benchmark suite](#4-run-the-sequential-benchmark-suite)
- [Hadoop Streaming](#hadoop-streaming)
- [MPI](#mpi)
- [Datasets and Graph Generator](#datasets-and-graph-generator)
- [Verified sequential baselines](#verified-sequential-baselines)
- [Repository Layout](#repository-layout)
- [Roadmap](#roadmap)
- [Links](#links)
- [Tech Used](#tech-used)
- [Acknowledgments](#acknowledgments)
- [License](#license)
- [Contact](#contact)

## Model State

The state at superstep `t` is three non-negative integers:

| Symbol | Compartment | Meaning |
| --- | --- | --- |
| S(t) | Susceptible | Not currently infected, but capable of being infected |
| I(t) | Infectious | Currently infected and able to transmit the disease |
| R(t) | Removed | Left the infectious group; can no longer transmit or be reinfected |

The Removed compartment does not distinguish between recovered and dead. The total population `N` stays constant, so at every superstep:

```
S(t) + I(t) + R(t) = N
```

Individuals move in one direction only: **Susceptible → Infectious → Removed**.

## Parameters

| Parameter | Description | Constraints |
| --- | --- | --- |
| `T` | Maximum number of days (supersteps) to run, set by `--maxIter` | Integer, T ≥ 1 |
| `N` | Number of vertices in the contact graph | Integer, N > 0, constant |
| `prev` | Probability that a vertex starts infectious | Finite, in [0, 1] |
| `β` | Baseline transmission probability per contact per day | Finite, in [0, 1] |
| `γ` | Daily recovery probability per infectious vertex | Finite, in [0, 1] |
| `P(t)` | Prevalence: the share of the population that is infectious, P(t) = I(t) / N, recalculated at the start of every superstep | 0 ≤ P(t) ≤ 1 |
| `K` | How strongly the population reacts to rising prevalence | K ≥ 0, constant. K = 0 means no behavioral adjustment; larger K means transmission drops faster as prevalence rises |

## Termination and Output

In a terminal, each trajectory row shows labeled counts, for example `Day: 100, Susceptible: 293, Infectious: 0, Removed: 4707`. When stdout is piped or redirected, the runner writes CSV with the header `day,S,I,R`. Use `--format labeled` or `--format csv` to select the format explicitly. Day −1 records the initial states. Day 0 records the counts after the first update. The runner always completes that first update, then stops when the infectious count reaches zero or it has completed `--maxIter` updates. The final row is included.

For the same graph, parameters, and seed, each implementation should produce identical daily counts. Every row must satisfy `S + I + R = N`.

## Graph-Based Model

In the graph-based version every vertex is an individual with its own state (S, I or R), on an undirected graph with synchronous steps.

At the start of each day, compute `P = I/N` and `betaEff = beta / (1 + K*P)` once for the whole graph. Each vertex uses its state and its neighbors’ states from the start of that day.

| State | Rule |
| --- | --- |
| S | With `k` infected neighbors, becomes I if `u < pInfect[k]`, where `pInfect[k] = 1 - (1 - betaEff)^k` |
| I | Becomes R if `u < gamma` |
| R | Stays R |

### Graph runner options

The sequential `graph` subcommand accepts six optional SIR arguments. They also define the target configuration for the parallel implementations.

| Option | Default | Meaning and range |
| --- | ---: | --- |
| `--beta=value` | 0.05 | Baseline transmission probability per contact per day, finite and in [0, 1] |
| `--K=value` | 10 | Prevalence reaction strength, finite and ≥ 0. Zero disables scaling. |
| `--gamma=value` | 0.10 | Daily recovery probability per infectious vertex, finite and in [0, 1] |
| `--prev=value` | 0.01 | Probability that each vertex starts infectious, finite and in [0, 1] |
| `--seed=value` | 12345 | Unsigned 64-bit integer |
| `--maxIter=value` | 1000 | Maximum simulated days, integer ≥ 1 |

Choose one input form: `--adj FILE`, `--weighted FILE`, or `--profiles FILE --relationships FILE`. With no input selector, the runner loads `data/pokec/pokec.adj`. Use `--format labeled|csv` to select the trajectory format and `--benchmark-csv FILE` to save a timing summary.

### Deterministic draws

Initialize vertex `v` as infectious if `draw.randomUnit(v, -1) < prev`, otherwise as susceptible. Use its original numeric ID for every draw so that reordering vertices or assigning them to different workers preserves its trajectory.

```text
h = splitmix64(seed XOR vertexId)
h = splitmix64(h XOR uint64_t(day))
u = binary64(h >> 11) × 2^-53
```

Each SplitMix64 call adds the golden-ratio increment to its input and applies the mixing sequence using unsigned 64-bit arithmetic with wraparound and logical right shifts. Day −1 encodes as `UINT64_MAX`. The upper 53 bits yield a draw in `[0, 1)`. For seed `12345` and original vertex ID `10`, the integer `h >> 11` is `8360402008499304` on day −1 and `7144215298541084` on day 0. [Seeded draw implementation](sequential/seeded_draw.h) · [Sebastiano Vigna’s public-domain SplitMix64 source](https://prng.di.unimi.it/splitmix64.c)

### Definitions

- `betaEff` is the transmission probability per infectious neighbor for this day. With `K = 0` it equals `beta`.
- `pInfect[k]` is the infection probability for a susceptible vertex with `k` infectious neighbors. Build the table in binary64 starting with `power = 1`. For each successive `k` starting at zero, store `1 - power`, then multiply `power` by `1 - betaEff`. This fixes the order of floating-point operations across implementations.

## Visualizer Idea

If all four programs print supersteps in an identical format, light simulations could be run side by side, similar to Wave2D, which would also make good presentation material.

## Quickstart Guide

### 1. Clone the repository

```sh
git clone https://github.com/sebas-ramir/SIR-DiseaseModel.git
cd SIR-DiseaseModel
```

Run the remaining commands from the repository root on Linux or macOS with Bash, a C++17 compiler, `curl`, `gzip`, `diff`, and either `sha256sum` or `shasum`. Allow 7 GiB of free space for a fresh setup. The extracted data occupies about 5.9 GiB, and each archive takes temporary space during extraction. Set `CXX` to select a compiler other than `g++`.

### 2. Run the quickstart script

```sh
./quickstart.sh
```

The script checks the 13 release files against the input hashes in the verification manifest. It downloads and extracts any missing or mismatched release file and verifies the weighted graph supplied with the repository. It then builds `build/sequential_run` and compares the trajectory from `data/synthetic/graph/graph.adj` with `sequential/results/graph.csv`. A successful comparison prints `PASS`. [Verification manifest](sequential/results/manifest.json)

```text
data/pokec/       soc-pokec-profiles.txt  soc-pokec-relationships.txt  pokec.adj
data/synthetic/graph/   graph.txt  graph.adj
data/synthetic/<nodes>/ <nodes>_profiles.txt  <nodes>_relationships.txt  <nodes>.adj  (5000, 500000, 5000000)
build/            sequential_run
```

### 3. Run a single graph

```sh
./build/sequential_run graph --weighted data/synthetic/graph/graph.txt > build/graph.csv
diff -u sequential/results/graph.csv build/graph.csv
```

A matching run gives an empty diff. The redirected trajectory is saved as CSV. On standard error, the runner prints `[METRIC] Start time` before loading the graph, then the vertex and contact counts. After flushing the final trajectory row, it prints `[METRIC] End time` and `[METRIC] Elapsed time`. The timestamps are in UTC and elapsed time is in milliseconds. These lines appear with or without `--benchmark-csv`.

```sh
./build/sequential_run graph                                  # data/pokec/pokec.adj by default
./build/sequential_run graph --adj data/pokec/pokec.adj --prev=0 --maxIter=1
./build/sequential_run graph --profiles data/synthetic/5000/5000_profiles.txt \
  --relationships data/synthetic/5000/5000_relationships.txt
```

### 4. Run the sequential benchmark suite

The sequential, Hadoop, and MPI benchmark suites use the same five prepared adjacency lists. When copying the project to another machine, include `sequential/results/` and these files at their repository-relative paths:

```text
data/synthetic/graph/graph.adj
data/synthetic/5000/5000.adj
data/synthetic/500000/500000.adj
data/synthetic/5000000/5000000.adj
data/pokec/pokec.adj
```

Quickstart installs all five adjacency lists. After it prints `PASS`, run the suite from the repository root.

```sh
bash ./sequential/sequential_run.cpp
```

The command compiles the simulator once on the current host with `g++ -std=c++17 -O2 -ffp-contract=off`. Set `CXX` to select another compiler. The Bash suite checks the SHA-256 hashes with `sha256sum` or `shasum`, then runs graph, 5K, 500K, 5M, and Pokec in that order. Each trial starts a fresh process, loads its adjacency list, and uses the six parameters in the read-only manifest, including seed `12345`. The terminal shows the hostname, each trial’s start, end and elapsed time, and each graph’s median.

The sequential suite runs **one timing trial per dataset**. It compares each full trajectory byte for byte with its reference CSV. Once all five match, it replaces the two timing summaries in `sequential/results/`.

| File | Contents |
| --- | --- |
| `graph.csv`, `5000.csv`, `500000.csv`, `5000000.csv`, `pokec.csv` | Reference daily S/I/R counts for each dataset. |
| `benchmarks.csv` | Five timing records, one per dataset, with trial number and hostname. Each row records `adj` in `input_format` and the selected file in `input_path`, along with the one-node, one-process, one-thread configuration, graph size, model parameters, UTC start and end times, and final counts. |
| `benchmark_medians.csv` | One row per dataset. With one trial, `trials` and `median_trial` are both 1, and `median_total_ms` equals that trial’s `total_ms`. |
| `manifest.json` | Read-only reference for model parameters, graph sizes, and SHA-256 checksums. |

To collect timings for a single graph, add `--benchmark-csv build/single-graph.csv` to a `graph` command. Each run appends one row. In both modes the final day and S/I/R counts match the last trajectory row. `completed_updates` excludes initialization on day −1. The stop reason is `extinction` when the final infectious count is zero and `max_iterations` otherwise.

The UTC timestamps mark the start and end of the measured run. A monotonic clock measures three durations in milliseconds.

| Column | Interval |
| --- | --- |
| `load_ms` | Reading, constructing, and validating the graph |
| `simulation_ms` | Vertex initialization through the final trajectory flush |
| `total_ms` | Both phases combined, also printed as `[METRIC] Elapsed time` on stderr |

Compilation, checksum verification, and benchmark-file writes happen outside the timed interval. To calculate speedup, divide sequential elapsed time by parallel elapsed time for the same graph, parameters, and timing interval.

## Hadoop Streaming

With the prepared adjacency files in place, build the C++ workers and check the local Program 3 pipeline. The driver runs `mapper | sort | reducer` once per simulated day and writes the trajectory to stdout.

```sh
cd parallelized/hadoop
make
./test.sh graph > ../../build/hadoop-local.csv
diff -u ../../sequential/results/graph.csv ../../build/hadoop-local.csv
```

From the same directory, submit to a **running cluster** with Hadoop Streaming and HDFS:

```sh
./run.sh graph --reducers 2 --output ../../build/hadoop-cluster.csv
diff -u ../../sequential/results/graph.csv ../../build/hadoop-cluster.csv
```

The launcher uses `hadoop jar` and `hdfs dfs`. Set `HADOOP_HOME` or `HADOOP_STREAMING_JAR` to locate the Streaming JAR. Use `HADOOP` and `HDFS` for alternate launcher paths. Worker binaries must run on the cluster nodes. Each run logs its HDFS working directory to stderr. Use `--work DIR` to select a fresh directory explicitly. The map-only job initializes the graph, then each daily job reads the previous job’s full output directory and reports state counts through counters.

**Disposable course cluster only.** The following wrapper clears temporary cluster data, reformats HDFS with the Program 3 helpers, runs the simulation, then stops the services. Replace `WORKERS` with the name of a worker list in `$HADOOP_HOME/etc/hadoop/`.

```sh
./all.sh WORKERS graph --reducers 2 > ../../build/hadoop-course.csv
```

### Hadoop benchmark

The default suite runs **one timing trial per dataset** in the order `graph`, `5000`, `500000`, `5000000`, and `pokec`. With four workers, initialization is map-only and each daily job requests eight reducers. YARN determines task placement.

**Use a disposable course cluster.** When trials need to run, the benchmark reformats HDFS before the first trial and stops the cluster on exit. Run it in an interactive terminal so you can answer the format prompt. For a long run over SSH, use a tmux session. The example uses the worker list at `$HADOOP_HOME/etc/hadoop/workers`.

```sh
cd parallelized/hadoop
bash ./benchmark.sh workers
```

Each trial must reproduce the sequential baseline byte for byte. If a run stops, repeat the command: verified trials are kept and skipped unless the code, parameters, worker list or host changed. Results go to `parallelized/hadoop/results/` (`benchmarks.csv`, `benchmark_medians.csv` and per-trial `logs/`) and update as each dataset finishes. Pass dataset names after the worker filename to run a subset. A worker list with another node count writes to `results/nodes-N/`, with two reducers per node, for scaling comparisons.

The benchmark and the named single-dataset commands load the prepared adjacency list for `graph`, `5000`, `500000`, `5000000`, or `pokec`. For other files use `--adj FILE`, `--weighted FILE`, or `--profiles FILE --relationships FILE` with the single-dataset commands. All three single-dataset scripts accept the six graph model options. Without `--output`, the trajectory goes to stdout and metrics and diagnostics go to stderr.

The scripts report the trajectory and times the same way the sequential runner does: labeled lines in a terminal, CSV when redirected or written with `--output`, and `--format labeled|csv` to choose. Standard error carries `[METRIC] Start time`, `End time` and `Elapsed time`, followed by the Hadoop phases: preparation, staging, initialization job, daily jobs and average daily job time. `--benchmark-csv FILE` appends a row with the sequential runner's columns. On a cluster it also needs `--nodes N`. The `load_ms` field includes preparation and staging. For the four-node benchmark, `compute_nodes=4` and `processes=4` record the configured node count, and `threads=2` records the configured reducers per node.

The committed sequential summary covers all five datasets. The Hadoop summary contains one verified timing each for `graph`, `5000`, `500000`, and `pokec`. The 5M Hadoop run exceeded the 10 GiB HDFS quota on day 0, so it has no elapsed-time result. For the four completed runs, `median_total_ms` is the single measured time. [Sequential timings](sequential/results/benchmark_medians.csv) · [Hadoop timings](parallelized/hadoop/results/benchmark_medians.csv)

## MPI

`parallelized/mpi/sir_mpi` runs the graph model with MPI, and its output is the same as the sequential results for any number of ranks. Every rank reads the whole prepared graph but only updates its own block of vertices, and keeps 1 byte of state for every vertex. Each day the ranks update their own vertices, send the ones that changed to everyone with `MPI_Allgather` and `MPI_Allgatherv`, and add up the counts with `MPI_Allreduce`. More details are in [parallelized/mpi/README.md](parallelized/mpi/README.md).

```sh
cd parallelized/mpi
make
# Quickstart supplies the .adj files. Optionally run ./prepare.sh to rebuild missing synthetic lists.
CSSmpdboot -n 4 -v           # lab machines: start the MPI ring
./test.sh                    # graph and 5000 with 1, 2 and 4 ranks, compared with sequential/results
./run.sh 8 500000 > ../../build/mpi-500000.csv
NPS=8 TRIALS=1 ./benchmark.sh   # five datasets, 8 ranks, one verified trial each
./scaling.sh                 # 5K, 500K and Pokec on 1 to 6 hosts, 1 and 2 ranks per host
```

By default MPI runs three trials at each of 1, 2, 4, and 8 ranks. The example selects one trial at eight ranks for comparison with the other suites. The named datasets read the same five prepared adjacency lists as the sequential and Hadoop benchmarks. `benchmark.sh` saves `trials.csv` (total, load, simulation, compute and communication time for each trial), `benchmark_medians.csv` (the median trial for each dataset, host count and rank count) and `benchmark.log` in `parallelized/mpi/results/`. `scaling.sh` repeats the benchmark on 1 to 6 hosts with 1 and 2 ranks per host and writes `scaling_table.csv` with speedups over 1 host running 1 rank. On Pokec, the simulation went from 4.703 s on 1 rank to 0.797 s on 6 hosts with 2 ranks each (5.90×), while loading stayed at 14 to 17 s. [MPI scaling results](parallelized/mpi/results/scaling_table.csv)

## Datasets and Graph Generator

The large datasets live in two public GitHub releases, [`pokec-data`](https://github.com/sebas-ramir/SIR-DiseaseModel/releases/tag/pokec-data) and [`synthetic-data`](https://github.com/sebas-ramir/SIR-DiseaseModel/releases/tag/synthetic-data), because GitHub rejects files over 100 MB. `quickstart.sh` fetches them, and the extracted files are ignored by git.

| File | Contents |
| --- | --- |
| `data/pokec/soc-pokec-relationships.txt` | Pokec directed edges, one `source<TAB>target` pair per line (1,632,803 users, 30,622,564 relationships) |
| `data/pokec/soc-pokec-profiles.txt` | One tab-separated profile per user, with the user ID in column 1 |
| `data/pokec/pokec.adj` | Prepared adjacency lists for Pokec, read with `--adj` |
| `data/synthetic/<nodes>/<nodes>_relationships.txt` and `_profiles.txt` | Generated graphs in the same layout as Pokec |
| `data/synthetic/<nodes>/<nodes>.adj` | Prepared adjacency written by GraphGen. Pass this file to the simulator with `--adj`. |
| `data/synthetic/graph/graph.txt` | Small weighted graph in `source=neighbor,weight;...` form, read with `--weighted` |

The readers treat each relationship as a mutual contact: they merge duplicates and reciprocal edges and skip self-loops, so Pokec's directed edges become one undirected contact each. Any implementation compared against the baselines must do the same. Original Pokec data is also available from [SNAP](https://snap.stanford.edu/data/soc-Pokec.html).

To make a new synthetic graph, build and run the generator. It takes a node count from 2 to 4,294,967,295 (the prepared graph reader's limit) and an optional output directory. Thousands separators are accepted. It writes `<nodes>_relationships.txt`, `<nodes>_profiles.txt`, and `<nodes>.adj` to `data/synthetic/<nodes>/` by default. An explicit output directory is used as given. For the 5,000,000-node dataset, the three outputs together occupy about 3.4 GB. Preparing adjacency also uses temporary disk space to sort contacts.

```sh
g++ -O2 -std=c++17 -o data/generator/GraphGen data/generator/*.cpp
./data/generator/GraphGen 500000 build/generated
```

The generator uses a fixed seed, but a regenerated graph is not guaranteed to match the shared files byte for byte (profile fields can differ between generator versions, and the C++ random distributions can differ between compilers and standard libraries). To compare against the baselines, use the downloaded files.

## Verified sequential baselines

During the original correctness checks, each dataset produced byte-identical CSVs in three sequential runs using the graph option defaults, including seed `12345`. An independent implementation reproduced every daily count, and the baselines regenerated after the day labels moved to −1/0 match those counts row for row. The prepared and raw Pokec inputs also produced identical trajectories. The manifest records the compiler, parameters, and SHA-256 hashes of the inputs, source files, and baseline CSVs. [Verification manifest](sequential/results/manifest.json)

| Dataset and daily CSV | Vertices | Final day | Final susceptible | Final removed |
| --- | ---: | ---: | ---: | ---: |
| [Weighted synthetic graph](sequential/results/graph.csv) | 3,000 | 100 | 0 | 3,000 |
| [Synthetic 5K](sequential/results/5000.csv) | 5,000 | 100 | 293 | 4,707 |
| [Synthetic 500K](sequential/results/500000.csv) | 500,000 | 140 | 32,939 | 467,061 |
| [Synthetic 5M](sequential/results/5000000.csv) | 5,000,000 | 169 | 332,075 | 4,667,925 |
| [Pokec](sequential/results/pokec.csv) | 1,632,803 | 168 | 464,355 | 1,168,448 |

The baselines were produced from the exact dataset files that `quickstart.sh` downloads. The manifest lists the SHA-256 of every input, and the script checks them, so a successful quickstart means you are comparing against the same data. Every verified trajectory ended when the infectious count reached zero. To check a parallel implementation, use the matching graph and parameters and compare its full daily CSV with the corresponding baseline.

## Repository Layout

| Directory | Contents |
| --- | --- |
| [sequential](sequential/) | C++17 graph runner, contact graph readers, seeded draws, and SIR transition rules |
| [parallelized](parallelized/) | Folders for the MPI, Hadoop Streaming, Pregel+, and MASS C++ implementations |
| [data/generator](data/generator/) | C++ graph generator |
| [data/pokec](data/pokec/) | Pokec dataset (downloaded, not stored in git) |
| [data/synthetic](data/synthetic/) | Generated graphs |
| [sequential results](sequential/results/) | Verified daily CSVs, reproducibility manifest, and timing CSVs produced by the benchmark suite |

## Roadmap

- [x] Sequential reference pseudocode
- [x] Pokec-style synthetic graph generator
- [x] Sequential graph-based SIR implementation
- [x] Three-run verification against an independent reference for four synthetic graphs and Pokec
- [x] MPI implementation, verified on the lab machines: graph and 5K with 1, 2 and 4 ranks, all five baselines with 8 ranks on 4 machines
- [x] MPI scaling on 1 to 6 hosts with 1 and 2 ranks per host for 5K, 500K and Pokec, every trial verified
- [x] Hadoop Streaming workers and iterative driver, with local baseline verification
- [x] Verify Hadoop Streaming on four nodes with eight daily reducers for graph, 5K, 500K, and Pokec
- [ ] Complete the 5M Hadoop benchmark
- [ ] Verify Hadoop Streaming on HDFS with one and two reducers
- [ ] Pregel+ implementation
- [x] MASS C++ implementation
- [ ] Compare each parallel framework’s daily CSVs with the sequential baselines
- [ ] Benchmarks and performance comparison
- [ ] Side-by-side visualizer for the four implementations

## Links
- [PubMed Central paper](https://pmc.ncbi.nlm.nih.gov/articles/PMC9212253/): fairly long, deeply math based
- [LibreTexts Mathematics: the SIR epidemic disease model](https://math.libretexts.org/Bookshelves/Applied_Mathematics/Mathematical_Biology_(Chasnov)/04%3A_Infectious_Disease_Modeling/4.03%3A_The_SIR_Epidemic_Disease_Model): short, light math
- [Research Square paper](https://assets-eu.researchsquare.com/files/rs-11019863/v1/16a98ce8-d501-4586-9440-1596b472ab01.pdf?c=1789538177): parallelizing with pthread, OpenMP and MPI
- [3Blue1Brown video](https://www.youtube.com/watch?v=gxAaO2rsdIs): the SIR epidemic model

## Tech Used
![C++](https://img.shields.io/badge/c++-%2300599C.svg?style=for-the-badge&logo=c%2B%2B&logoColor=white)
![MPI](https://img.shields.io/badge/MPI-implemented-blue?style=for-the-badge)
![Hadoop](https://img.shields.io/badge/Hadoop-Streaming-yellow?style=for-the-badge&logo=apachehadoop&logoColor=white)
![Pregel+](https://img.shields.io/badge/Pregel%2B-planned-lightgrey?style=for-the-badge)
![MASS C++](https://img.shields.io/badge/MASS%20C%2B%2B-implemented-blue?style=for-the-badge)

## Acknowledgments
* [Pokec social network dataset](https://snap.stanford.edu/data/soc-Pokec.html), Stanford Network Analysis Project (SNAP)
* [Img Shields](https://shields.io)

## License
Distributed under the MIT License. See [LICENSE](LICENSE) for more information.

## Contact
[![GitHub](https://img.shields.io/badge/GitHub-sebas--ramir-black.svg?style=normal&logo=github&logoColor=white)](https://github.com/sebas-ramir)
