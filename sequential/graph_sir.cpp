#ifndef GRAPH_SIR_CPP
#define GRAPH_SIR_CPP

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "contact_graph.h"
#include "graph_model.h"

using namespace std;

/// Report initial counts on day -1, then one row per completed day until extinction or maxIter.
/// Draws use original vertex IDs so the same seed works across graph layouts.
template <typename DrawProvider, typename Writer>
void Simulate_Graph(const ContactGraph& graph, const GraphParameters& parameters,
                    const DrawProvider& drawProvider, Writer&& writer) {
    validateGraphParameters(parameters);
    if (graph.vertexCount == 0) {
        throw invalid_argument("The contact graph must not be empty.");
    }

    vector<VertexState> current(graph.vertexCount);
    StateCounts counts;
    for (uint64_t v = 0; v < graph.vertexCount; ++v) {
        current[v] = initialVertexState(graph.originalId[v], parameters.prev, drawProvider);
        counts.add(current[v]);
    }
    writer(initialGraphDay, counts.s, counts.i, counts.r);

    vector<VertexState> next(graph.vertexCount);
    InfectionTable table;
    for (int64_t day = 0; day < parameters.maxIter; ++day) {
        table.setBeta(effectiveBeta(parameters.beta, parameters.K, counts.i, graph.vertexCount));
        StateCounts nextCounts;
        for (uint64_t v = 0; v < graph.vertexCount; ++v) {
            uint64_t exposures = 0;
            if (current[v] == VertexState::Susceptible) {
                for (uint32_t neighbor : graph.neighborsOf(v)) {
                    if (current[neighbor] == VertexState::Infectious) {
                        ++exposures;
                    }
                }
            }
            next[v] = advanceVertex(current[v], exposures, graph.originalId[v], day,
                                    parameters.gamma, table, drawProvider);
            nextCounts.add(next[v]);
        }
        current.swap(next);
        counts = nextCounts;
        if (counts.s + counts.i + counts.r != static_cast<int64_t>(graph.vertexCount)) {
            throw logic_error("Population invariant violated on day " + to_string(day) + ".");
        }
        writer(day, counts.s, counts.i, counts.r);
        if (counts.i == 0) {
            break;
        }
    }
}

#endif  // GRAPH_SIR_CPP
