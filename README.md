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
  - [Run the sequential simulator](#run-the-sequential-simulator)
  - [2. Build the generator](#2-build-the-generator)
  - [3. Generate a graph](#3-generate-a-graph)
  - [4. Download the Pokec dataset](#4-download-the-pokec-dataset)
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
| A C++17 compiler such as `g++` | Building the sequential runner and the optional graph generator |
| `curl` and `gzip` | Downloading and extracting the Pokec dataset |
| About 2.5 GB of free disk space | The Pokec dataset (0.6 GB download, 2.2 GB extracted) |

### 1. Clone the repository

```sh
git clone https://github.com/sebas-ramir/SIR-DiseaseModel.git
cd SIR-DiseaseModel
```

If you have an SSH key set up with GitHub, `git clone git@github.com:sebas-ramir/SIR-DiseaseModel.git` works too. Run all later commands from the repository root. The clone is small, because the Pokec dataset is not stored in git (see step 4).

### Run the sequential simulator

From the repository root, build the C++17 runner and compare its output on the included 3,000-vertex weighted graph with the saved baseline. The verification build used GCC 13.3.0 with floating-point contraction disabled.

```sh
mkdir -p build
g++ -std=c++17 -O2 -ffp-contract=off sequential/sequential_run.cpp -o build/sequential_run
./build/sequential_run graph --weighted data/synthetic/graph.txt > build/graph.csv
diff -u parallelized/results/sequential/graph.csv build/graph.csv
```

A matching run gives an empty diff and exit status 0. The runner writes `day,S,I,R` to standard output and the loaded vertex and contact counts to standard error. The aggregate population model can run directly from initial counts and rates.

```sh
./build/sequential_run population --N 100 --I0 1 --beta 0.15 --gamma 0.10 --maxIter 10
```

### 2. Build the generator

```sh
g++ -O2 -std=c++17 -o data/generator/GraphGen data/generator/*.cpp
```

### 3. Generate a graph

Run it and enter the number of nodes when prompted. Thousands separators are accepted.

```sh
./data/generator/GraphGen
Enter the desired number of nodes: 500,000
```

You can also pass the count as an argument, with an optional output directory:

```sh
./data/generator/GraphGen 500000
./data/generator/GraphGen 500000 /path/to/output
```

Two files are written to `data/synthetic/` unless you give another output directory. They are named after the node count, so you can tell which run created them:

| File | Contents |
| --- | --- |
| `500000_relationships.txt` | Directed edges, one `source<TAB>target` pair per line, 1-based IDs, grouped by source, with no self-loops or duplicates |
| `500000_profiles.txt` | One tab-separated profile per user: ID, public flag, completion percentage, gender, region, last login, registration date, age |

A 5,000,000-node graph takes about 1.8 GB of disk space, so check your free space before generating very large graphs. Generated files are ignored by git because of their size.

#### Download the shared synthetic graphs

The verified baselines (see [Verified sequential baselines](#verified-sequential-baselines)) were produced from the 5,000-, 500,000- and 5,000,000-node graphs. To compare against them, use these exact files instead of generating your own. They are published as compressed files in the public [`synthetic-data` release](https://github.com/sebas-ramir/SIR-DiseaseModel/releases/tag/synthetic-data), so **no GitHub login is needed**. Run this from the repository root:

```sh
cd data/synthetic
BASE=https://github.com/sebas-ramir/SIR-DiseaseModel/releases/download/synthetic-data
for n in 5000 500000 5000000; do
  curl -fLO $BASE/${n}_relationships.txt.gz
  curl -fLO $BASE/${n}_profiles.txt.gz
done
gzip -d *.txt.gz
cd ../..
```

The 5,000,000-node pair is about 550 MB to download and 1.8 GB extracted, so download only the sizes you need. With the GitHub CLI, `gh release download synthetic-data --repo sebas-ramir/SIR-DiseaseModel --dir data/synthetic` fetches all six files in one step. The smaller `data/synthetic/graph.txt` is already in the repository.

### 4. Download the Pokec dataset

The real Pokec social network (1,632,803 users and 30,622,564 directed relationships) is too large for a normal git repository, because GitHub rejects files over 100 MB. It is hosted as compressed files in the [`pokec-data` release](https://github.com/sebas-ramir/SIR-DiseaseModel/releases/tag/pokec-data) instead. The release is public, so **no GitHub login is needed** to download it.

From the repository root:

```sh
cd data/pokec
BASE=https://github.com/sebas-ramir/SIR-DiseaseModel/releases/download/pokec-data
curl -fLO $BASE/soc-pokec-relationships.txt.gz
curl -fLO $BASE/soc-pokec-profiles.txt.gz
gzip -d soc-pokec-relationships.txt.gz soc-pokec-profiles.txt.gz
cd ../..
```

If you have the GitHub CLI, `gh release download pokec-data --repo sebas-ramir/SIR-DiseaseModel --dir data/pokec` fetches both files in one step. The original dataset is also available from [SNAP](https://snap.stanford.edu/data/soc-Pokec.html).

The extracted files are ignored by git, so they never end up in a commit by accident:

| File | Size | Contents |
| --- | --- | --- |
| `soc-pokec-relationships.txt` | 404 MB | Directed edges, one `source<TAB>target` pair per line |
| `soc-pokec-profiles.txt` | 1.7 GB | One tab-separated profile per user, with the user ID in column 1 |

The generated graphs use the same layout, so the same code can read either one.

Run Pokec directly from the two extracted files. The reader treats each relationship as a mutual contact, merges duplicates and reciprocal edges, and skips self-loops. Use the same two options for a generated profiles/relationships pair.

```sh
./build/sequential_run graph --profiles data/pokec/soc-pokec-profiles.txt \
  --relationships data/pokec/soc-pokec-relationships.txt > build/pokec.csv
diff -u parallelized/results/sequential/pokec.csv build/pokec.csv
```

If a prepared adjacency file is available, use `--adj FILE`. Invoking `graph` without an input selector uses `data/pokec/pokec.adj`.

## Verified sequential baselines

Each dataset produced byte-identical CSVs in three sequential runs using the graph option defaults, including seed `12345`. An independent implementation reproduced every daily count, and the baselines regenerated after the day labels moved to −1/0 match those counts row for row. The prepared and raw Pokec inputs also produced identical trajectories. The manifest records the compiler, parameters, and SHA-256 hashes of the inputs, source files, and baseline CSVs. [Verification manifest](parallelized/results/sequential/manifest.json)

| Dataset and daily CSV | Vertices | Final day | Final susceptible | Final removed |
| --- | ---: | ---: | ---: | ---: |
| [Weighted synthetic graph](parallelized/results/sequential/graph.csv) | 3,000 | 100 | 0 | 3,000 |
| [Synthetic 5K](parallelized/results/sequential/5000.csv) | 5,000 | 100 | 293 | 4,707 |
| [Synthetic 500K](parallelized/results/sequential/500000.csv) | 500,000 | 140 | 32,939 | 467,061 |
| [Synthetic 5M](parallelized/results/sequential/5000000.csv) | 5,000,000 | 169 | 332,075 | 4,667,925 |
| [Pokec](parallelized/results/sequential/pokec.csv) | 1,632,803 | 168 | 464,355 | 1,168,448 |

The baselines were produced from the exact synthetic files in the [`synthetic-data` release](https://github.com/sebas-ramir/SIR-DiseaseModel/releases/tag/synthetic-data) and the Pokec files from the [`pokec-data` release](https://github.com/sebas-ramir/SIR-DiseaseModel/releases/tag/pokec-data). The manifest lists the SHA-256 of every input. Before comparing results, confirm that your extracted files are identical, for example:

```sh
sha256sum data/synthetic/5000_profiles.txt data/synthetic/5000_relationships.txt
grep -A3 '"5000": {' parallelized/results/sequential/manifest.json
```

Every verified trajectory ended when the infectious count reached zero. To check a parallel implementation, use the matching graph and parameters and compare its full daily CSV with the corresponding baseline.

## Repository Layout

| Directory | Contents |
| --- | --- |
| [sequential](sequential/) | C++17 runner, graph readers, seeded draws, and both SIR models |
| [parallelized](parallelized/) | Folders for the MPI, Hadoop Streaming, Pregel+, and MASS C++ implementations |
| [data/generator](data/generator/) | C++ graph generator |
| [data/pokec](data/pokec/) | Pokec dataset (downloaded, not stored in git) |
| [data/synthetic](data/synthetic/) | Generated graphs |
| [sequential results](parallelized/results/sequential/) | Verified daily CSVs and their reproducibility manifest |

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
