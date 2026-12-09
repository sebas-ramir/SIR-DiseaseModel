/// MPI version of the graph SIR simulation.
///
/// Every rank reads the whole graph but only updates its own block of vertices:
/// rank r owns vertices r * N / size up to (r + 1) * N / size - 1.
/// Every rank keeps the state of all N vertices (1 byte each), so it can look at any neighbor.
///
/// Each day:
///   1. update my vertices using the states from the start of the day
///   2. send the vertices that changed to all ranks (MPI_Allgather + MPI_Allgatherv)
///   3. add up the S, I, R counts (MPI_Allreduce), rank 0 prints the day
///
/// The draws and update rules come from sequential/, so the output is the same as the sequential results.
///
/// Usage: mpirun -np N ./sir_mpi ADJ_FILE [beta K gamma prev seed maxIter]
///        defaults:                       0.05 10 0.10 0.01 12345 1000
/// Output: day,S,I,R on stdout, times on stderr (rank 0 only).

#include <mpi.h>

#include <iomanip>
#include <iostream>
#include <set>
#include <string>
#include <vector>

#include "../../sequential/graph_input.cpp"
#include "../../sequential/graph_model.h"
#include "../../sequential/seeded_draw.h"
#include "../../sequential/timer.h"

using namespace std;

/// Adds up S, I, R of my vertices over all ranks. Every rank gets the totals.
static StateCounts globalCounts(const vector<VertexState>& state, uint64_t first, uint64_t last) {
    StateCounts mine;
    for (uint64_t v = first; v < last; v++) {
        mine.add(state[v]);
    }
    long long local[3] = {mine.s, mine.i, mine.r};
    long long total[3];
    MPI_Allreduce(local, total, 3, MPI_LONG_LONG, MPI_SUM, MPI_COMM_WORLD);

    StateCounts counts;
    counts.s = total[0];
    counts.i = total[1];
    counts.r = total[2];
    return counts;
}

/// Sends my changed vertices to all ranks, gets theirs, and applies all of them,
/// so every rank has the same states again. A vertex only moves one step: S to I, or I to R.
static void shareChanges(vector<uint32_t>& changed, vector<VertexState>& state, int mpi_size) {
    // first tell everyone how many vertices each rank changed
    int myCount = changed.size();
    vector<int> counts(mpi_size);
    MPI_Allgather(&myCount, 1, MPI_INT, counts.data(), 1, MPI_INT, MPI_COMM_WORLD);

    // where each rank's part starts in the combined list
    vector<int> displs(mpi_size);
    int total = 0;
    for (int r = 0; r < mpi_size; r++) {
        displs[r] = total;
        total += counts[r];
    }

    // then send the vertex numbers themselves (uint32_t is an unsigned int)
    vector<uint32_t> allChanged(total);
    MPI_Allgatherv(changed.data(), myCount, MPI_UNSIGNED, allChanged.data(), counts.data(), displs.data(),
                   MPI_UNSIGNED, MPI_COMM_WORLD);

    for (uint32_t v : allChanged) {
        if (state[v] == VertexState::Susceptible) {
            state[v] = VertexState::Infectious;
        } else {
            state[v] = VertexState::Removed;
        }
    }
}

/// Rank 0 prints which vertices each rank owns and on which machine.
/// Returns the number of different machines (only on rank 0).
static int printRanks(uint64_t N, int my_rank, int mpi_size) {
    char name[MPI_MAX_PROCESSOR_NAME] = {};
    int length = 0;
    MPI_Get_processor_name(name, &length);
    vector<char> allNames(mpi_size * MPI_MAX_PROCESSOR_NAME);
    MPI_Gather(name, MPI_MAX_PROCESSOR_NAME, MPI_CHAR, allNames.data(), MPI_MAX_PROCESSOR_NAME, MPI_CHAR, 0,
               MPI_COMM_WORLD);
    if (my_rank != 0) {
        return 0;
    }

    set<string> machines;
    for (int r = 0; r < mpi_size; r++) {
        string host = &allNames[r * MPI_MAX_PROCESSOR_NAME];
        machines.insert(host);
        cerr << "rank[" << r << "]'s range = " << N * r / mpi_size << " ~ " << N * (r + 1) / mpi_size - 1
             << " on " << host << '\n';
    }
    return machines.size();
}

int main(int argc, char** argv) {
    MPI_Init(&argc, &argv);
    int my_rank = 0;
    int mpi_size = 1;
    MPI_Comm_rank(MPI_COMM_WORLD, &my_rank);
    MPI_Comm_size(MPI_COMM_WORLD, &mpi_size);

    try {
        // ---- arguments: the file, then the six model parameters in a fixed order ----
        if (argc < 2 || argc > 8) {
            throw invalid_argument("usage: mpirun -np N ./sir_mpi ADJ_FILE [beta K gamma prev seed maxIter]");
        }
        string path = argv[1];
        GraphParameters p;  // team defaults: 0.05 10 0.10 0.01 12345 1000
        if (argc > 2) p.beta = stod(argv[2]);
        if (argc > 3) p.K = stod(argv[3]);
        if (argc > 4) p.gamma = stod(argv[4]);
        if (argc > 5) p.prev = stod(argv[5]);
        if (argc > 6) p.seed = stoull(argv[6]);
        if (argc > 7) p.maxIter = stoll(argv[7]);
        validateGraphParameters(p);

        // ---- load: every rank reads the whole graph ----
        MPI_Barrier(MPI_COMM_WORLD);
        Timer total;
        total.start();
        ContactGraph graph = Read_Prepared_Adjacency(path);
        uint64_t N = graph.vertexCount;
        uint64_t first = N * my_rank / mpi_size;        // my first vertex
        uint64_t last = N * (my_rank + 1) / mpi_size;   // one past my last vertex
        MPI_Barrier(MPI_COMM_WORLD);  // wait for the slowest rank
        double loadMs = total.getElapsedMs();
        if (my_rank == 0) {
            cerr << "Loaded " << N << " vertices, " << graph.neighbors.size() / 2 << " contacts.\n";
        }
        int machines = printRanks(N, my_rank, mpi_size);

        // ---- start states: every rank sets up all vertices with the same draws, no messages needed ----
        SeededDraw draw(p.seed);
        vector<VertexState> state(N);
        for (uint64_t v = 0; v < N; v++) {
            state[v] = initialVertexState(graph.originalId[v], p.prev, draw);
        }
        StateCounts counts = globalCounts(state, first, last);
        if (my_rank == 0) {
            cout << "day,S,I,R\n" << initialGraphDay << ',' << counts.s << ',' << counts.i << ',' << counts.r << '\n';
        }

        // ---- one superstep per day ----
        InfectionTable table;
        vector<uint32_t> changed;
        Timer phase;
        double computeMs = 0.0;      // updating my vertices
        double communicateMs = 0.0;  // MPI calls, including waiting for slower ranks

        for (int64_t day = 0; day < p.maxIter; day++) {
            phase.start();
            table.setBeta(effectiveBeta(p.beta, p.K, counts.i, N));

            // state[] is not changed in this loop, so every vertex sees the start-of-day states
            changed.clear();
            for (uint64_t v = first; v < last; v++) {
                uint64_t exposures = 0;  // number of infectious neighbors
                if (state[v] == VertexState::Susceptible) {
                    for (uint32_t neighbor : graph.neighborsOf(v)) {
                        if (state[neighbor] == VertexState::Infectious) {
                            exposures++;
                        }
                    }
                }
                VertexState next = advanceVertex(state[v], exposures, graph.originalId[v], day, p.gamma, table, draw);
                if (next != state[v]) {
                    changed.push_back(v);
                }
            }
            computeMs += phase.getElapsedMs();

            phase.start();
            shareChanges(changed, state, mpi_size);
            counts = globalCounts(state, first, last);
            communicateMs += phase.getElapsedMs();

            if (my_rank == 0) {
                cout << day << ',' << counts.s << ',' << counts.i << ',' << counts.r << '\n';
            }
            // all ranks have the same counts, so they all stop on the same day
            if (counts.i == 0) {
                break;
            }
        }

        // ---- times: rank 0 prints the slowest rank's compute and communication time ----
        double slowestCompute = 0.0;
        double slowestCommunicate = 0.0;
        MPI_Reduce(&computeMs, &slowestCompute, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
        MPI_Reduce(&communicateMs, &slowestCommunicate, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
        if (my_rank == 0) {
            cout.flush();
            double totalMs = total.getElapsedMs();
            cerr << fixed << setprecision(6);
            cerr << "[METRIC] Elapsed time = " << totalMs << " ms\n";
            cerr << "[METRIC] Loading time = " << loadMs << " ms\n";
            cerr << "[METRIC] Simulation time = " << totalMs - loadMs << " ms\n";
            cerr << "[METRIC] Compute time (slowest rank) = " << slowestCompute << " ms\n";
            cerr << "[METRIC] Communication time (slowest rank) = " << slowestCommunicate << " ms\n";
            cerr << "[METRIC] Ranks = " << mpi_size << ", compute nodes = " << machines << '\n';
        }
    } catch (const exception& e) {
        // a bad file on one rank would leave the others waiting forever, so stop them all
        cerr << "error on rank " << my_rank << ": " << e.what() << "\n";
        MPI_Abort(MPI_COMM_WORLD, 1);
    }

    MPI_Finalize();
    return 0;
}
