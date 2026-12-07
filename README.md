<div align="center">
 <h1>SIR-DiseaseModel<br/>Graph-Based SIR Epidemic Simulation</h1>
 <img alt="License: MIT" src="https://img.shields.io/badge/License-MIT-brightgreen?style=normal"/>
 <img alt="C++17" src="https://img.shields.io/badge/C%2B%2B-17-00599C?style=normal&logo=cplusplus&logoColor=white"/>
 <img alt="Status" src="https://img.shields.io/badge/status-in%20development-orange?style=normal"/>
</div>
<br/>

CSS534 Team 5 uses a C++17 **SIR (Susceptible-Infectious-Removed) epidemic simulation** as the sequential reference for planned implementations in **MPI**, **Hadoop Streaming**, **Pregel+**, and **MASS C++**. In the graph model, the fraction of the population that is infectious can reduce transmission per contact. Each infectious individual has the same recovery probability γ each day. Each superstep uses the states at the start of the day and applies all transitions together. Every graph implementation should produce the same trajectory for the same graph, parameters, and seed.

## Table of Contents
- [Model State](#model-state)
- [Parameters](#parameters)
- [Termination and Output](#termination-and-output)
- [Aggregate Population Model](#aggregate-population-model)
  - [Update Rules](#update-rules)
- [Graph-Based Model](#graph-based-model)
  - [Graph runner options](#graph-runner-options)
  - [Deterministic draws](#deterministic-draws)
  - [Definitions](#definitions)
- [Visualizer Idea](#visualizer-idea)
- [Quickstart Guide](#quickstart-guide)
  - [Prerequisites](#prerequisites)
  - [1. Clone the repository](#1-clone-the-repository)
  - [2. Run the quickstart script](#2-run-the-quickstart-script)
  - [3. Run the sequential simulator](#3-run-the-sequential-simulator)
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
| `T` | Maximum number of days (supersteps) to run | Integer, T ≥ 0 for the population model and T ≥ 1 for the graph model |
| `N` | Total number of individuals | Integer, N > 0, constant |
| `I(0)` | Infectious individuals at the start | Integer, ≥ 0 |
| `R(0)` | Individuals already removed before the start | Integer, ≥ 0, and 0 ≤ I(0) + R(0) ≤ N |
| `S(0)` | Susceptible individuals at the start | Calculated: S(0) = N − I(0) − R(0) |
| `β` | Baseline transmission probability per contact per day on the graph, or daily transmission rate in the population model | Finite, in [0, 1] on the graph or ≥ 0 in the population model |
| `γ` | Constant daily recovery probability per infectious vertex, or daily removal rate in the population model | Finite, in [0, 1] on the graph or ≥ 0 in the population model |
| `P(t)` | Prevalence: the share of the population that is infectious, P(t) = I(t) / N, recalculated at the start of every superstep | 0 ≤ P(t) ≤ 1 |
| `K` | How strongly the population reacts to rising prevalence | K ≥ 0, constant. K = 0 means no behavioral adjustment; larger K means transmission drops faster as prevalence rises |

## Termination and Output

The simulation runs for at most `T` supersteps, one day each, and stops earlier if `I(t) = 0`. The trajectory writer emits the CSV header `day,S,I,R`, a row for the initial counts, and a row after each completed superstep, including the terminal day. The two models label the rows differently:

| Model | Initial row | Row after superstep `k` (k = 1, 2, …) | Stops |
| --- | --- | --- | --- |
| Population | day 0 | day `k` | Before a superstep that would start with `I = 0` |
| Graph (sequential and MASS) | day −1 | day `k − 1`, the day whose draws it used | After the first superstep that ends with `I = 0`, so at least one superstep always runs |

All implementations must produce **deterministic and identical** population counts for the same input parameters. These conditions must hold throughout: `S(t) ≥ 0`, `I(t) ≥ 0`, `R(t) ≥ 0`, and `S(t) + I(t) + R(t) = N`.

## Aggregate Population Model

The aggregate population model advances one day in five steps.

1. **Calculates new infections** from the infection rate (β).
2. **Calculates new removals** from the removal rate (γ).
3. **Updates the population** by applying both changes at once, using the counts from the start of the superstep.
4. **Records results**: the updated S, I and R counts and the current timestep.
5. **Checks termination**: stops if the maximum number of supersteps is reached or the infectious population is zero.

### Update Rules

```
NewInfections(t) = β × S(t) × I(t) / N
NewRemovals(t)   = γ × I(t)
```

The population model rounds each expectation to the nearest integer, rounds exact halves up, and clamps the resulting counts to these bounds.

```
0 ≤ NewInfections(t) ≤ S(t)
0 ≤ NewRemovals(t)   ≤ I(t)
```

Both transitions are applied simultaneously:

```
S(t + 1) = S(t) − NewInfections(t)
I(t + 1) = I(t) + NewInfections(t) − NewRemovals(t)
R(t + 1) = R(t) + NewRemovals(t)
```

## Graph-Based Model

In the graph-based version every vertex is an individual with its own state (S, I or R), on an undirected graph with synchronous steps.

At the start of each day, compute `P = I/N` and `betaEff = beta / (1 + K*P)` once for the whole graph. Each vertex uses its state and its neighbors’ states from the start of that day.

| State | Rule |
| --- | --- |
| S | With `k` infected neighbors, becomes I if `u < pInfect[k]`, where `pInfect[k] = 1 - (1 - betaEff)^k` |
| I | Becomes R if `u < gamma` |
| R | Stays R |

Bind the run’s seed once with `SeededDraw draw(seed)`. Each vertex uses `u = draw.randomUnit(vertexId, day)`. The graph model, like the MASS implementation, labels the initial counts day −1 and the transition that uses day `d` draws day `d`. It always runs at least one transition and stops after the first day with `I = 0`, so `--prev=0 --maxIter=1` emits two rows, day −1 and day 0.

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

The proposed distributed launcher takes positional arguments before the SIR options. The sequential `graph` subcommand uses its graph input selectors, as in the second example.

```text
<distributed-runner> user pass machinefile port nProc nThr graphFile [options]
<sequential-runner> graph --adj data/pokec/pokec.adj --prev=0 --maxIter=1
```

### Deterministic draws

Initialize vertex `v` as infectious if `draw.randomUnit(v, -1) < prev`, otherwise as susceptible. Use its original numeric ID for every draw so that reordering vertices or assigning them to different workers preserves its trajectory.

```text
h = splitmix64(seed XOR vertexId)
h = splitmix64(h XOR uint64_t(day))
u = binary64(h >> 11) × 2^-53
```

Each SplitMix64 call adds the golden-ratio increment to its input and applies the mixing sequence using unsigned 64-bit arithmetic with wraparound and logical right shifts. Day −1 encodes as `UINT64_MAX`. The upper 53 bits yield a draw in `[0, 1)`. For seed `12345` and original vertex ID `10`, the integer `h >> 11` is `8360402008499304` on day −1 and `7144215298541084` on day 0. [Seeded draw implementation](sequential/seeded_draw.cpp) · [Sebastiano Vigna’s public-domain SplitMix64 source](https://prng.di.unimi.it/splitmix64.c)

### Definitions

- `betaEff` is the transmission probability per infectious neighbor for this day. With `K = 0` it equals `beta`.
- `pInfect[k]` is the infection probability for a susceptible vertex with `k` infectious neighbors. Build the table in binary64 starting with `power = 1`. For each successive `k` starting at zero, store `1 - power`, then multiply `power` by `1 - betaEff`. This fixes the order of floating-point operations across implementations.

## Visualizer Idea

If all four programs print supersteps in an identical format, light simulations could be run side by side, similar to Wave2D, which would also make good presentation material.

## Quickstart Guide

### Prerequisites

| Tool | Used for |
| --- | --- |
| `git` | Cloning the repository |
| A C++17 compiler such as `g++` | Building the sequential runner |
| `curl`, `gzip` and `sha256sum` | Downloading, extracting and verifying the datasets |
| About 5 GB of free disk space | All datasets (about 1.2 GB download, 4.5 GB extracted) |

### 1. Clone the repository

```sh
git clone https://github.com/sebas-ramir/SIR-DiseaseModel.git
cd SIR-DiseaseModel
```

Run all later commands from the repository root. The clone is small, because the datasets are not stored in git.

### 2. Run the quickstart script

```sh
./quickstart.sh
```

The script downloads every dataset, checks each file against the SHA-256 in the [verification manifest](sequential/results/manifest.json), builds `build/sequential_run`, and checks the runner against the saved baseline. It is safe to run again: files that are already correct are skipped, and a missing or corrupted file is downloaded again. Everyone ends up with the same files in the same places:

```text
data/pokec/       soc-pokec-profiles.txt  soc-pokec-relationships.txt  pokec.adj
data/synthetic/   graph.txt  {5000,500000,5000000}_{profiles,relationships}.txt
build/            sequential_run
```

### 3. Run the sequential simulator

```sh
./build/sequential_run graph --weighted data/synthetic/graph.txt > build/graph.csv
diff -u sequential/results/graph.csv build/graph.csv
```

A matching run gives an empty diff. The runner writes `day,S,I,R` to standard output and the loaded vertex and contact counts to standard error. Other inputs and the population model:

```sh
./build/sequential_run graph                                  # data/pokec/pokec.adj by default
./build/sequential_run graph --adj data/pokec/pokec.adj --prev=0 --maxIter=1
./build/sequential_run graph --profiles data/synthetic/5000_profiles.txt \
  --relationships data/synthetic/5000_relationships.txt
./build/sequential_run population --N 100 --I0 1 --beta 0.15 --gamma 0.10 --maxIter 10
```

## Datasets and Graph Generator

The datasets live in two public GitHub releases, [`pokec-data`](https://github.com/sebas-ramir/SIR-DiseaseModel/releases/tag/pokec-data) and [`synthetic-data`](https://github.com/sebas-ramir/SIR-DiseaseModel/releases/tag/synthetic-data), because GitHub rejects files over 100 MB. `quickstart.sh` fetches them, and the extracted files are ignored by git.

| File | Contents |
| --- | --- |
| `data/pokec/soc-pokec-relationships.txt` | Pokec directed edges, one `source<TAB>target` pair per line (1,632,803 users, 30,622,564 relationships) |
| `data/pokec/soc-pokec-profiles.txt` | One tab-separated profile per user, with the user ID in column 1 |
| `data/pokec/pokec.adj` | Prepared adjacency lists for Pokec, read with `--adj` |
| `data/synthetic/{5000,500000,5000000}_relationships.txt` and `_profiles.txt` | Generated graphs in the same layout as Pokec |
| `data/synthetic/graph.txt` | Small weighted graph in `source=neighbor,weight;...` form, read with `--weighted` |

The readers treat each relationship as a mutual contact: they merge duplicates and reciprocal edges and skip self-loops, so Pokec's directed edges become one undirected contact each. Any implementation compared against the baselines must do the same. Original Pokec data is also available from [SNAP](https://snap.stanford.edu/data/soc-Pokec.html).

To make a new synthetic graph, build and run the generator. It takes a node count (thousands separators are accepted) and an optional output directory, and writes `<nodes>_relationships.txt` and `<nodes>_profiles.txt` to `data/synthetic/` by default. A 5,000,000-node graph needs about 1.8 GB.

```sh
g++ -O2 -std=c++17 -o data/generator/GraphGen data/generator/*.cpp
./data/generator/GraphGen 500000 [/path/to/output]
```

The generator uses a fixed seed, but a regenerated graph is not guaranteed to match the shared files byte for byte (profile fields can differ between generator versions, and the C++ random distributions can differ between compilers and standard libraries). To compare against the baselines, use the downloaded files.

## Verified sequential baselines

Each dataset produced byte-identical CSVs in three sequential runs using the graph option defaults, including seed `12345`. An independent implementation reproduced every daily count, and the baselines regenerated after the day labels moved to −1/0 match those counts row for row. The prepared and raw Pokec inputs also produced identical trajectories. The manifest records the compiler, parameters, and SHA-256 hashes of the inputs, source files, and baseline CSVs. [Verification manifest](sequential/results/manifest.json)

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
| [sequential](sequential/) | C++17 runner, graph readers, seeded draws, and both SIR models |
| [parallelized](parallelized/) | Folders for the MPI, Hadoop Streaming, Pregel+, and MASS C++ implementations |
| [data/generator](data/generator/) | C++ graph generator |
| [data/pokec](data/pokec/) | Pokec dataset (downloaded, not stored in git) |
| [data/synthetic](data/synthetic/) | Generated graphs |
| [sequential results](sequential/results/) | Verified daily CSVs and their reproducibility manifest |

## Roadmap

- [x] Sequential reference pseudocode
- [x] Pokec-style synthetic graph generator
- [x] Sequential graph and population implementations
- [x] Three-run verification against an independent reference for four synthetic graphs and Pokec
- [ ] MPI implementation
- [ ] Hadoop Streaming implementation
- [ ] Pregel+ implementation
- [ ] MASS C++ implementation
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
![MPI](https://img.shields.io/badge/MPI-planned-lightgrey?style=for-the-badge)
![Hadoop](https://img.shields.io/badge/Hadoop-planned-lightgrey?style=for-the-badge&logo=apachehadoop&logoColor=white)
![Pregel+](https://img.shields.io/badge/Pregel%2B-planned-lightgrey?style=for-the-badge)
![MASS C++](https://img.shields.io/badge/MASS%20C%2B%2B-planned-lightgrey?style=for-the-badge)

## Acknowledgments
* [Pokec social network dataset](https://snap.stanford.edu/data/soc-Pokec.html), Stanford Network Analysis Project (SNAP)
* [Img Shields](https://shields.io)

## License
Distributed under the MIT License. See [LICENSE](LICENSE) for more information.

## Contact
[![GitHub](https://img.shields.io/badge/GitHub-sebas--ramir-black.svg?style=normal&logo=github&logoColor=white)](https://github.com/sebas-ramir)
