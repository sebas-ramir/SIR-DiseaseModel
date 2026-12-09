/// Hadoop Streaming reducer for the graph SIR model: advances every vertex by one day.
/// Usage:  reducer <day> <seed> <beta> <K> <gamma> <I> <N>
/// where I is the infectious count at the start of the day and N the (fixed) vertex count.
/// Input is the sorted mapper output; each vertex ID's group holds one V record and any number of E records.
/// Output is the updated V records, and the new state counts are reported as Streaming counters.
/// Every reducer receives the same arguments, so all of them apply the same model.

#include <optional>

#include "../../sequential/seeded_draw.h"
#include "records.h"

/// The inputs shared by every reducer of one daily job.
struct DayParameters {
    GraphParameters model;
    int64_t day = 0;
    uint64_t infectious = 0;
    uint64_t population = 0;
};

/// All shuffled values for one vertex ID; the vertex record and its exposures arrive in any order.
struct VertexGroup {
    VertexRecord vertex;
    uint64_t exposures = 0;
    bool hasVertex = false;
};

/// Emits one updated record per vertex ID and reports the new state counts.
static void runDay(const DayParameters& p) {
    const SeededDraw draw(p.model.seed);
    InfectionTable table;
    table.setBeta(effectiveBeta(p.model.beta, p.model.K, p.infectious, p.population));
    StateCounts counts;
    optional<VertexGroup> group;

    auto emitGroup = [&] {
        VertexRecord& vertex = group->vertex;
        if (!group->hasVertex) {
            throw runtime_error("vertex " + to_string(vertex.id) + " has exposures but no vertex record");
        }
        if (group->exposures > vertex.neighbors.size()) {
            throw runtime_error("vertex " + to_string(vertex.id) + " has more exposures than neighbors");
        }
        vertex.state = advanceVertex(vertex.state, group->exposures, vertex.id, p.day, p.model.gamma, table, draw);
        writeVertexRecord(vertex);
        counts.add(vertex.state);
    };

    forEachLine([&](const string& line, uint64_t row) {
        if (line.empty()) {
            return;
        }
        uint64_t id;
        string value;
        splitRecord(line, row, id, value);
        if (!group || group->vertex.id != id) {
            if (group) {
                emitGroup();
            }
            group.emplace();
            group->vertex.id = id;
        }
        if (value == "E") {
            ++group->exposures;
        } else if (group->hasVertex) {
            throw rowError(row, "second vertex record for vertex " + to_string(id));
        } else {
            parseVertexValue(value, row, group->vertex);
            group->hasVertex = true;
        }
    });
    if (group) {
        emitGroup();
    }
    reportCounts(counts);
}

/// Reads the seven arguments; model parameters get the same checks as the sequential runner.
static DayParameters readArguments(char** argv) {
    DayParameters p;
    const uint64_t day = requireUnsigned("day", argv[1]);
    p.model.seed = requireUnsigned("seed", argv[2]);
    p.model.beta = requireNumber("beta", argv[3]);
    p.model.K = requireNumber("K", argv[4]);
    p.model.gamma = requireNumber("gamma", argv[5]);
    p.infectious = requireUnsigned("I", argv[6]);
    p.population = requireUnsigned("N", argv[7]);
    validateGraphParameters(p.model);
    if (day > static_cast<uint64_t>(INT64_MAX) || p.population == 0 || p.infectious > p.population) {
        throw invalid_argument("day, I or N is out of range (I <= N, N > 0).");
    }
    p.day = static_cast<int64_t>(day);
    return p;
}

int main(int argc, char** argv) {
    ios::sync_with_stdio(false);
    if (argc != 8) {
        cerr << "usage: reducer <day> <seed> <beta> <K> <gamma> <I> <N>\n";
        return 2;
    }
    try {
        runDay(readArguments(argv));
    } catch (const invalid_argument& error) {
        cerr << "error: " << error.what() << "\n";
        return 2;
    } catch (const exception& error) {
        cerr << "reducer: " << error.what() << "\n";
        return 1;
    }
    return 0;
}
