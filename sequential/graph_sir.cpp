#ifndef GRAPH_SIR_CPP
#define GRAPH_SIR_CPP

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "contact_graph.h"
#include "graph_model.h"
#include "trajectory_writer.h"

using namespace std;

/// Receives one trajectory record: (day, S, I, R).
using GraphWriter = TrajectoryWriter;

/// Counts the vertices in each state.
static inline StateCounts countStates(const vector<VertexState>& states) {
    StateCounts counts;
    for (VertexState state : states) {
        counts.add(state);
    }
    return counts;
}

/// Throws invalid_argument if the parameters are out of range or the graph is empty.
static inline void validateGraphInputs(const ContactGraph& graph, const GraphParameters& parameters) {
    validateGraphParameters(parameters);
    if (graph.vertexCount == 0) {
        throw invalid_argument("The contact graph must not be empty.");
    }
}

/// Sets each vertex infectious if its day -1 draw is below prev, otherwise susceptible.
template <typename DrawProvider>
static vector<VertexState> initializeStates(const ContactGraph& graph, double prev,
                                            const DrawProvider& drawProvider) {
    vector<VertexState> states(graph.vertexCount);
    for (uint64_t v = 0; v < graph.vertexCount; ++v) {
        states[v] = initialVertexState(graph.originalId[v], prev, drawProvider);
    }
    return states;
}

/// Counts the neighbors of vertex v that are infectious in the given states.
static inline uint64_t countInfectiousNeighbors(const ContactGraph& graph, const vector<VertexState>& states, uint64_t v) {
    uint64_t k = 0;
    for (uint32_t neighbor : graph.neighborsOf(v)) {
        if (states[neighbor] == VertexState::Infectious) {
            ++k;
        }
    }
    return k;
}

/// Advances every vertex by one day, reading only current and writing only next.
template <typename DrawProvider>
static void advanceOneDay(const ContactGraph& graph, const GraphParameters& parameters, int64_t day,
                          InfectionTable& table, const DrawProvider& drawProvider,
                          const vector<VertexState>& current, vector<VertexState>& next) {
    for (uint64_t v = 0; v < graph.vertexCount; ++v) {
        const uint64_t exposures = current[v] == VertexState::Susceptible ? countInfectiousNeighbors(graph, current, v) : 0;
        next[v] = advanceVertex(current[v], exposures, graph.originalId[v], day, parameters.gamma, table, drawProvider);
    }
}

/// Defensive check required by the model: throws logic_error if the counts do not add up to the population.
static inline void checkPopulation(const StateCounts& counts, uint64_t population, int64_t day) {
    if (counts.s + counts.i + counts.r != static_cast<int64_t>(population)) {
        throw logic_error("Population invariant violated on day " + to_string(day) + ".");
    }
}

/// Runs the sequential graph-based SIR simulation. The initial counts are reported as day -1 and the transition using draws for day d as day d,
/// matching the MASS implementation. The loop always runs at least one transition and stops after the first day on which no vertex is infectious.
/// DrawProvider must offer randomUnit(uint64_t originalId, int64_t day) returning a draw in [0, 1), such as SeededDraw.
/// Each day uses only the states at the start of that day and applies all transitions together.
/// Throws invalid_argument for out-of-range parameters or an empty graph and logic_error if S + I + R stops equaling N.
template <typename DrawProvider>
void Simulate_Graph(const ContactGraph& graph, const GraphParameters& parameters,
                    const DrawProvider& drawProvider, const TrajectoryWriter& writer) {
    validateGraphInputs(graph, parameters);

    vector<VertexState> current = initializeStates(graph, parameters.prev, drawProvider);
    vector<VertexState> next(graph.vertexCount);

    StateCounts counts = countStates(current);
    writer(initialGraphDay, counts.s, counts.i, counts.r);

    InfectionTable table;
    for (int64_t day = 0; day < parameters.maxIter; ++day) {
        table.setBeta(effectiveBeta(parameters.beta, parameters.K, counts.i, graph.vertexCount));

        advanceOneDay(graph, parameters, day, table, drawProvider, current, next);
        current.swap(next);

        counts = countStates(current);
        checkPopulation(counts, graph.vertexCount, day);
        writer(day, counts.s, counts.i, counts.r);
        if (counts.i == 0) {
            break;
        }
    }
}

#endif  // GRAPH_SIR_CPP
