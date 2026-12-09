#ifndef HADOOP_RECORDS_H
#define HADOOP_RECORDS_H

/// Record types, parsing and output shared by the Hadoop Streaming mapper and reducer.
/// Records use the vertex ID as the shuffle key, then a tab, then the value:
///   V state [neighborId ...]   a vertex, its state (S, I or R) and its adjacency
///   E                          one exposure of the key vertex by an infectious neighbor

#include <cstdint>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "../../sequential/graph_model.h"
#include "../../sequential/numeric_parse.h"

using namespace std;

/// One vertex as it travels between jobs.
struct VertexRecord {
    uint64_t id = 0;
    VertexState state = VertexState::Susceptible;
    vector<uint64_t> neighbors;
};

/// Reports each nonzero local count with the Streaming counter format.
static inline void reportCounts(const StateCounts& counts) {
    if (counts.s > 0) cerr << "reporter:counter:SIR,S," << counts.s << "\n";
    if (counts.i > 0) cerr << "reporter:counter:SIR,I," << counts.i << "\n";
    if (counts.r > 0) cerr << "reporter:counter:SIR,R," << counts.r << "\n";
}


// ---------------------------------------------------------------------------
// Parsing
// ---------------------------------------------------------------------------

/// Builds the error thrown for a bad input row, naming the row.
static inline runtime_error rowError(uint64_t row, const string& message) {
    return runtime_error("row " + to_string(row) + ": " + message);
}

/// Parses a command-line number, or throws invalid_argument naming it.
static inline double requireNumber(const string& name, const string& text) {
    double value;
    if (!parseDouble(text, value)) {
        throw invalid_argument(name + " must be a number, got '" + text + "'");
    }
    return value;
}

/// Parses a command-line unsigned integer, or throws invalid_argument naming it.
static inline uint64_t requireUnsigned(const string& name, const string& text) {
    uint64_t value;
    if (!parseUnsigned(text, value)) {
        throw invalid_argument(name + " must be an unsigned 64-bit integer, got '" + text + "'");
    }
    return value;
}

/// Reads every remaining whitespace-separated vertex ID from the stream.
static inline vector<uint64_t> readNeighbors(istream& fields, uint64_t row) {
    vector<uint64_t> neighbors;
    string text;
    while (fields >> text) {
        uint64_t id;
        if (!parseUnsigned(text, id)) {
            throw rowError(row, "invalid neighbor ID '" + text + "'");
        }
        neighbors.push_back(id);
    }
    return neighbors;
}

/// Splits "id<TAB>value" into its key and value text.
static inline void splitRecord(const string& line, uint64_t row, uint64_t& id, string& value) {
    const size_t tab = line.find('\t');
    if (tab == string::npos || !parseUnsigned(line.substr(0, tab), id)) {
        throw rowError(row, "expected 'id<TAB>value'");
    }
    value = line.substr(tab + 1);
}

// The wire format uses one letter per state, in VertexState order.
inline constexpr string_view wireStates = "SIR";

/// Parses the value "V state [neighborId ...]" of a vertex record whose key is already in vertex.id.
static inline void parseVertexValue(const string& value, uint64_t row, VertexRecord& vertex) {
    istringstream fields(value);
    string type, state;
    if (!(fields >> type >> state) || type != "V" || state.size() != 1) {
        throw rowError(row, "expected 'V state [neighbors...]'");
    }
    const auto index = wireStates.find(state[0]);
    if (index == string_view::npos) {
        throw rowError(row, "expected 'V state [neighbors...]'");
    }
    vertex.state = static_cast<VertexState>(index);
    vertex.neighbors = readNeighbors(fields, row);
}


// ---------------------------------------------------------------------------
// Input and output
// ---------------------------------------------------------------------------

/// Calls handle(line, row) for each line of stdin, with the row number counted from 1 and any trailing CR removed.
template <typename Handler>
static void forEachLine(Handler handle) {
    string line;
    uint64_t row = 0;
    while (getline(cin, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        handle(line, ++row);
    }
}

/// Writes "id<TAB>V state [neighbors...]".
static inline void writeVertexRecord(const VertexRecord& vertex) {
    cout << vertex.id << "\tV " << wireStates[static_cast<size_t>(vertex.state)];
    for (uint64_t neighbor : vertex.neighbors) {
        cout << ' ' << neighbor;
    }
    cout << '\n';
}

#endif  // HADOOP_RECORDS_H
