/// Hadoop Streaming mapper for the graph SIR model. Reads stdin, writes records to stdout.
/// Usage:  mapper init <seed> <prev>   (map-only job over the prepared adjacency rows)
///         mapper daily                (one row per vertex from the last completed job)
///         mapper defaults             (model defaults for the shell driver)
///         mapper number <value>       (a number written as the benchmark CSV records it)
/// Records use the vertex ID as the shuffle key, then a tab, then the value:
///   V state [neighborId ...]   a vertex, its state (S, I or R) and its adjacency
///   E                          one exposure of the key vertex by an infectious neighbor

#include <iomanip>
#include <limits>

#include "../../sequential/seeded_draw.h"
#include "records.h"

/// Emits the initial record of every vertex from its prepared row "id neighborId ...";
/// it starts infectious when its day -1 draw is below prev.
static void runInitialization(const GraphParameters& parameters) {
    const SeededDraw draw(parameters.seed);
    StateCounts counts;
    forEachLine([&](const string& line, uint64_t row) {
        istringstream fields(line);
        string idText;
        if (!(fields >> idText)) {
            return;
        }
        VertexRecord vertex;
        if (!parseUnsigned(idText, vertex.id)) {
            throw rowError(row, "invalid vertex ID '" + idText + "'");
        }
        vertex.neighbors = readNeighbors(fields, row);
        vertex.state = initialVertexState(vertex.id, parameters.prev, draw);
        counts.add(vertex.state);
        writeVertexRecord(vertex);
    });
    reportCounts(counts);
}

/// Re-emits every vertex record, plus one exposure per neighbor of a vertex that starts the day infectious.
/// Whether that vertex recovers today is decided by the reducer; it exposes its neighbors either way.
static void runDaily() {
    forEachLine([](const string& line, uint64_t row) {
        if (line.empty()) {
            return;
        }
        VertexRecord vertex;
        string value;
        splitRecord(line, row, vertex.id, value);
        parseVertexValue(value, row, vertex);
        writeVertexRecord(vertex);
        if (vertex.state == VertexState::Infectious) {
            for (uint64_t neighbor : vertex.neighbors) {
                cout << neighbor << "\tE\n";
            }
        }
    });
}

int main(int argc, char** argv) {
    ios::sync_with_stdio(false);
    const string mode = argc > 1 ? argv[1] : "";
    try {
        if (mode == "defaults" && argc == 2) {
            const GraphParameters p;
            cout << setprecision(numeric_limits<double>::max_digits10)
                 << p.beta << ' ' << p.K << ' ' << p.gamma << ' ' << p.prev << ' '
                 << p.seed << ' ' << p.maxIter << '\n';
        } else if (mode == "number" && argc == 3) {
            cout << setprecision(numeric_limits<double>::max_digits10) << requireNumber("value", argv[2]) << '\n';
        } else if (mode == "daily" && argc == 2) {
            runDaily();
        } else if (mode == "init" && argc == 4) {
            GraphParameters parameters;
            parameters.seed = requireUnsigned("seed", argv[2]);
            parameters.prev = requireNumber("prev", argv[3]);
            validateGraphParameters(parameters);
            runInitialization(parameters);
        } else {
            cerr << "usage: mapper init <seed> <prev> | mapper daily | mapper defaults | mapper number <value>\n";
            return 2;
        }
    } catch (const invalid_argument& error) {
        cerr << "error: " << error.what() << "\n";
        return 2;
    } catch (const exception& error) {
        cerr << "mapper: " << error.what() << "\n";
        return 1;
    }
    return 0;
}
