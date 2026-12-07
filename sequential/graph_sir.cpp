#ifndef GRAPH_SIR_CPP
#define GRAPH_SIR_CPP

#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "contact_graph.h"
#include "trajectory_writer.h"

using namespace std;

/// Vertex state; vertices only move Susceptible -> Infectious -> Removed.
enum class VertexState : uint8_t { Susceptible, Infectious, Removed };

/// Parameters of the graph model, defaulting to the documented runner options.
struct GraphParameters {
    double beta = 0.05;
    double K = 10.0;
    double gamma = 0.10;
    double prev = 0.01;
    uint64_t seed = 12345;
    int64_t maxIter = 1000;
};

/// Receives one trajectory record: (day, S, I, R).
using GraphWriter = TrajectoryWriter;

/// Number of vertices in each state at one point in time.
struct StateCounts {
    int64_t s = 0;
    int64_t i = 0;
    int64_t r = 0;
};

/// Counts the vertices in each state.
static inline StateCounts countStates(const vector<VertexState>& states) {
    StateCounts counts;
    for (VertexState state : states) {
        if (state == VertexState::Susceptible) {
            ++counts.s;
        } else if (state == VertexState::Infectious) {
            ++counts.i;
        } else {
            ++counts.r;
        }
    }
    return counts;
}

/// Throws invalid_argument if a parameter is out of range. The runner calls this before loading any data.
static inline void validateGraphParameters(const GraphParameters& parameters) {
    if (!isfinite(parameters.beta) || parameters.beta < 0.0 || parameters.beta > 1.0 ||
        !isfinite(parameters.gamma) || parameters.gamma < 0.0 || parameters.gamma > 1.0 ||
        !isfinite(parameters.prev) || parameters.prev < 0.0 || parameters.prev > 1.0) {
        throw invalid_argument("beta, gamma and prev must be finite and in [0, 1].");
    }
    if (!isfinite(parameters.K) || parameters.K < 0.0) {
        throw invalid_argument("K must be finite and nonnegative.");
    }
    if (parameters.maxIter < 1) {
        throw invalid_argument("maxIter must be at least 1.");
    }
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
        const double u = drawProvider.randomUnit(graph.originalId[v], -1);
        states[v] = u < prev ? VertexState::Infectious : VertexState::Susceptible;
    }
    return states;
}

/// Computes the transmission probability per infectious neighbor for a day, dampened by prevalence.
static inline double effectiveBeta(const GraphParameters& parameters, int64_t infectious, uint64_t population) {
    const double prevalence = static_cast<double>(infectious) / static_cast<double>(population);
    return parameters.beta / (1.0 + parameters.K * prevalence);
}

/// Builds pInfect[k] = 1 - (1 - betaEff)^k for k from 0 through maxDegree.
/// Uses repeated multiplication instead of pow so every implementation performs the same floating-point operations.
/// Fills the caller's table in place so no memory is allocated per day.
static void buildInfectionTable(double betaEff, uint64_t maxDegree, vector<double>& pInfect) {
    pInfect.resize(maxDegree + 1);
    const double q = 1.0 - betaEff;
    double power = 1.0;
    for (uint64_t k = 0; k <= maxDegree; ++k) {
        pInfect[k] = 1.0 - power;
        power = power * q;
    }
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

/// Computes the state of vertex v on the next day from the states at the start of the day.
/// A susceptible vertex becomes infectious if its draw is below pInfect[k] for its k infectious neighbors.
/// An infectious vertex becomes removed if its draw is below gamma. A removed vertex stays removed.
template <typename DrawProvider>
static VertexState nextVertexState(const ContactGraph& graph, const vector<VertexState>& current, uint64_t v,
                                   int64_t day, double gamma, const vector<double>& pInfect,
                                   const DrawProvider& drawProvider) {
    if (current[v] == VertexState::Susceptible) {
        const uint64_t k = countInfectiousNeighbors(graph, current, v);
        if (drawProvider.randomUnit(graph.originalId[v], day) < pInfect[k]) {
            return VertexState::Infectious;
        }
    } else if (current[v] == VertexState::Infectious) {
        if (drawProvider.randomUnit(graph.originalId[v], day) < gamma) {
            return VertexState::Removed;
        }
    }
    return current[v];
}

/// Advances every vertex by one day, reading only current and writing only next.
template <typename DrawProvider>
static void advanceOneDay(const ContactGraph& graph, const GraphParameters& parameters, int64_t day,
                          const vector<double>& pInfect, const DrawProvider& drawProvider,
                          const vector<VertexState>& current, vector<VertexState>& next) {
    for (uint64_t v = 0; v < graph.vertexCount; ++v) {
        next[v] = nextVertexState(graph, current, v, day, parameters.gamma, pInfect, drawProvider);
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
    writer(-1, counts.s, counts.i, counts.r);

    vector<double> pInfect;
    for (int64_t day = 0; day < parameters.maxIter; ++day) {
        const double betaEff = effectiveBeta(parameters, counts.i, graph.vertexCount);
        buildInfectionTable(betaEff, graph.maxDegree, pInfect);

        advanceOneDay(graph, parameters, day, pInfect, drawProvider, current, next);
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
