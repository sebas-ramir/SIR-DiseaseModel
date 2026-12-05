<div align="center">
 <h1>SIR-DiseaseModel<br/>Graph-Based SIR Epidemic Simulation</h1>
 <img alt="License: MIT" src="https://img.shields.io/badge/License-MIT-brightgreen?style=normal"/>
 <img alt="C++17" src="https://img.shields.io/badge/C%2B%2B-17-00599C?style=normal&logo=cplusplus&logoColor=white"/>
 <img alt="Status" src="https://img.shields.io/badge/status-in%20development-orange?style=normal"/>
</div>
<br/>

CSS534 Team 5 is comparing a sequential **SIR (Susceptible-Infectious-Removed) epidemic simulation** with parallel versions built on **MPI**, **Hadoop Streaming**, **Pregel+**, and **MASS C++**. The infection (β) and removal (γ) rates depend on the current state of the population. The simulation advances in fixed time steps called supersteps: each superstep computes the flows between compartments from the counts at the start of that step, then applies them all at once. Every implementation should produce the same results for the same inputs.

## Table of Contents
- [Model State](#model-state)
- [Parameters](#parameters)
- [Termination and Output](#termination-and-output)
- [Sequential Approach](#sequential-approach)
  - [Update Rules](#update-rules)
- [Graph-Based Model](#graph-based-model)
  - [Definitions](#definitions)
- [Visualizer Idea](#visualizer-idea)
- [Quickstart Guide](#quickstart-guide)
  - [Prerequisites](#prerequisites)
  - [1. Clone the repository](#1-clone-the-repository)
  - [2. Build the generator](#2-build-the-generator)
  - [3. Generate a graph](#3-generate-a-graph)
  - [4. Download the Pokec dataset](#4-download-the-pokec-dataset)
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
| `T` | Maximum number of days (supersteps) to run | Integer, T ≥ 0 |
| `N` | Total number of individuals | Integer, N > 0, constant |
| `I(0)` | Infectious individuals at the start | Integer, ≥ 0 |
| `R(0)` | Individuals already removed before the start | Integer, ≥ 0, and 0 ≤ I(0) + R(0) ≤ N |
| `S(0)` | Susceptible individuals at the start | Calculated: S(0) = N − I(0) − R(0) |
| `β₀` | Baseline rate at which infectious individuals transmit the disease, per day | Optional, β₀ ≥ 0 |
| `γ₀` | Rate at which infectious individuals recover or otherwise leave the infectious group, per day | Optional, γ₀ ≥ 0 |
| `P(t)` | Prevalence: the share of the population that is infectious, P(t) = I(t) / N, recalculated at the start of every superstep | 0 ≤ P(t) ≤ 1 |
| `K` | How strongly the population reacts to rising prevalence | K ≥ 0, constant. K = 0 means no behavioral adjustment; larger K means transmission drops faster as prevalence rises |

If the optional `K` and `P` route is implemented, the effective infection rate β(t) and effective removal rate γ(t) must be calculated for each timestep.

## Termination and Output

The simulation runs for at most `T` supersteps, one day each, and stops earlier if `I(t) = 0`. It records the state at `t = 0`, then after every superstep. Each output record contains:

| Field | Meaning |
| --- | --- |
| `t` | Current superstep |
| `S(t)`, `I(t)`, `R(t)` | Number of susceptible, infectious and removed individuals |
| `β(t)` | Effective infection rate |
| `γ(t)` | Effective removal rate |

All implementations must produce **deterministic and identical** population counts for the same input parameters. These conditions must hold throughout: `S(t) ≥ 0`, `I(t) ≥ 0`, `R(t) ≥ 0`, and `S(t) + I(t) + R(t) = N`.

## Sequential Approach

For each superstep the algorithm:

1. **Calculates new infections** from the infection rate (β).
2. **Calculates new removals** from the removal rate (γ).
3. **Updates the population** by applying both changes at once, using the counts from the start of the superstep.
4. **Records results**: the updated S, I and R counts and the current timestep.
5. **Checks termination**: stops if the maximum number of supersteps is reached or the infectious population is zero.

## Update Rules

```
NewInfections(t) = β × S(t) × I(t) / N
NewRemovals(t)   = γ × I(t)
```

Results are converted to integers with one consistent rounding method, then bounded:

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

**Constants:** `beta`, `gamma`, `K`, `initPrevalence`, `global_seed`, `MAX_STEPS`.

**Derived at each step:** `P = I/N` and `betaEff = beta / (1 + K*P)`, computed once, globally, from the infectious count at the start of the step.

**Per-step rules** (using the previous step's states):

| State | Rule |
| --- | --- |
| S | With `k` infected neighbors, becomes I if `u < pInfect[k]`, where `pInfect[k] = 1 - (1 - betaEff)^k` |
| I | Becomes R if `u < gamma` |
| R | Stays R |

Here `u = uniform01(global_seed, vertexId, step)`.

**Rules for deterministic results:**
- Use a stateless hash RNG on `uint64_t`, keyed on seed, vertex and step. `rand()` is not deterministic.
- Build `pInfect[k]` by repeated multiplication, not `std::pow`, which is not deterministic.
- A vertex `v` starts infectious if `uniform01(seed, v, -1) < initPrevalence`.
- Every implementation reads the same graph file.

**Loop:** initialize states, then while `I > 0` and `step < MAX_STEPS`: compute `betaEff`, update every vertex, and log `(step, S, I, R)`.

## Definitions

- **`betaEff`**: the effective transmission probability per infected neighbor this step, `beta / (1 + K × I/N)`. It drops as prevalence rises, while `beta` and `K` never change.
- **`pInfect[]`**: a lookup table of `p = 1 - (1 - betaEff)^k`. It is built at the start of each superstep, after collecting the current state of every vertex, and passed to each vertex during the update phase. Instead of every vertex computing an exponential, it looks up the value for its number of infected neighbors, `k`.

## Visualizer Idea
If all four programs print supersteps in an identical format, light simulations could be run side by side, similar to Wave2D, which would also make good presentation material.

## Quickstart Guide

### Prerequisites

| Tool | Used for |
| --- | --- |
| `git` | Cloning the repository |
| A C++17 compiler such as `g++` | Building the graph generator |
| `curl` and `gunzip` | Downloading and extracting the Pokec dataset |
| About 2.5 GB of free disk space | The Pokec dataset (0.6 GB download, 2.2 GB extracted) |

### 1. Clone the repository

```sh
git clone https://github.com/sebas-ramir/SIR-DiseaseModel.git
cd SIR-DiseaseModel
```

If you have an SSH key set up with GitHub, `git clone git@github.com:sebas-ramir/SIR-DiseaseModel.git` works too. Run all later commands from the repository root. The clone is small, because the Pokec dataset is not stored in git (see step 4).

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

A 5,000,000-node graph takes about 1.8 GB of disk space, so check your free space before generating very large graphs. Generated files are ignored by git.

### 4. Download the Pokec dataset

The real Pokec social network (1,632,803 users and 30,622,564 directed relationships) is too large for a normal git repository, because GitHub rejects files over 100 MB. It is hosted as compressed files in the [`pokec-data` release](https://github.com/sebas-ramir/SIR-DiseaseModel/releases/tag/pokec-data) instead. The release is public, so **no GitHub login is needed** to download it.

From the repository root:

```sh
cd data/pokec
BASE=https://github.com/sebas-ramir/SIR-DiseaseModel/releases/download/pokec-data
curl -fLO -C - $BASE/soc-pokec-relationships.txt.gz
curl -fLO -C - $BASE/soc-pokec-profiles.txt.gz
```

`-C -` resumes an interrupted download if you run the same command again. Then check the downloads, extract them, and return to the repository root:

```sh
sha256sum -c - <<'EOF'
53e7b6f788a7f6b23e6b193eb41ce53e38b6d557bc5fe6230e2ddba851374584  soc-pokec-relationships.txt.gz
0d100aeccf7c033ea9cc6a884a1b64ac632d50fb98b1d1c00a1f825014afb707  soc-pokec-profiles.txt.gz
EOF
gunzip soc-pokec-relationships.txt.gz soc-pokec-profiles.txt.gz
cd ../..
```

On macOS, use `shasum -a 256 -c -` in place of `sha256sum -c -`. Both checks should print `OK`. Afterwards, `wc -l data/pokec/*.txt` should report 30,622,564 lines for the relationships file and 1,632,803 for the profiles file.

If you have the GitHub CLI, `gh release download pokec-data --repo sebas-ramir/SIR-DiseaseModel --dir data/pokec` fetches both files in one step. The original dataset is also available from [SNAP](https://snap.stanford.edu/data/soc-Pokec.html).

The extracted files are ignored by git, so they never end up in a commit by accident:

| File | Size | Contents |
| --- | --- | --- |
| `soc-pokec-relationships.txt` | 404 MB | Directed edges, one `source<TAB>target` pair per line |
| `soc-pokec-profiles.txt` | 1.7 GB | One tab-separated profile per user, with the user ID in column 1 |

The generated graphs use the same layout, so the same code can read either one.

## Repository Layout

| Directory | Contents |
| --- | --- |
| [sequential](sequential/) | Pseudocode for the sequential graph-based and population-count SIR models |
| [parallelized](parallelized/) | Folders for the MPI, Hadoop Streaming, Pregel+, and MASS C++ implementations |
| [data/generator](data/generator/) | C++ graph generator |
| [data/pokec](data/pokec/) | Pokec dataset (downloaded, not stored in git) |
| [data/synthetic](data/synthetic/) | Generated graphs |
| [results](parallelized/results/) | Run results |

## Roadmap

- [x] Sequential reference pseudocode
- [x] Pokec-style synthetic graph generator
- [ ] Sequential implementation
- [ ] MPI implementation
- [ ] Hadoop Streaming implementation
- [ ] Pregel+ implementation
- [ ] MASS C++ implementation
- [ ] Cross-implementation correctness checks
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
