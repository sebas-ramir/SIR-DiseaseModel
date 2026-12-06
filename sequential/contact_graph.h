#ifndef CONTACT_GRAPH_H
#define CONTACT_GRAPH_H

#include <cstdint>
#include <vector>

using namespace std;

// Readers build these compressed sparse row arrays. Simulations traverse them
// through neighborsOf and use originalId to identify vertices across runs.
struct ContactGraph {
    uint64_t vertexCount = 0;
    uint64_t maxDegree = 0;
    vector<uint64_t> originalId;
    vector<uint64_t> offsets;
    vector<uint32_t> neighbors;

    struct NeighborRange {
        using Iterator = vector<uint32_t>::const_iterator;
        Iterator first, last;
        Iterator begin() const { return first; }
        Iterator end() const { return last; }
    };

    NeighborRange neighborsOf(const uint64_t vertex) const {
        return {.first = neighbors.cbegin() + offsets[vertex], .last = neighbors.cbegin() + offsets[vertex + 1]};
    }
};

#endif  // CONTACT_GRAPH_H
