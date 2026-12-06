#ifndef GRAPH_INPUT_CPP
#define GRAPH_INPUT_CPP

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <memory>
#include <queue>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "contact_graph.h"

using namespace std;

/// Builds the message "file:row: problem" used for every input error.
static inline string inputError(const string& path, uint64_t row, const string& problem) {
    return path + ":" + to_string(row) + ": " + problem;
}

/// Parses text made only of decimal digits as an unsigned 64-bit integer.
/// <returns>True if the whole text was a valid number that fits in 64 bits.</returns>
static inline bool parseUnsigned(string_view text, uint64_t& value) {
    if (text.empty()) {
        return false;
    }
    uint64_t result = 0;
    for (char c : text) {
        if (c < '0' || c > '9') {
            return false;
        }
        const auto digit = static_cast<uint64_t>(c - '0');
        if (result > (numeric_limits<uint64_t>::max() - digit) / 10) {
            return false;
        }
        result = result * 10 + digit;
    }
    value = result;
    return true;
}

/// Calls onRow(line, rowNumber) for every non-blank line of the file, with rows numbered from 1 (blank lines still count) and any trailing carriage return removed.
/// Throws runtime_error if the file cannot be opened or read.
template <typename RowHandler>
static void forEachRow(const string& path, RowHandler onRow) {
    // The read buffer must be installed before the file is opened, or libstdc++ ignores it.
    vector<char> buffer(1 << 20);
    ifstream in;
    in.rdbuf()->pubsetbuf(buffer.data(), static_cast<streamsize>(buffer.size()));
    in.open(path, ios::in | ios::binary);
    if (!in) {
        throw runtime_error("Cannot open " + path + ".");
    }

    string line;
    uint64_t row = 0;
    while (getline(in, line)) {
        ++row;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        onRow(string_view(line), row);
    }
    if (in.bad()) {
        throw runtime_error("Failed while reading " + path + ".");
    }
}

/// Sorts the IDs and throws runtime_error naming the file if any ID is declared twice.
static void sortAndRejectDuplicates(vector<uint64_t>& ids, const string& path) {
    sort(ids.begin(), ids.end());
    if (const auto repeated = adjacent_find(ids.begin(), ids.end()); repeated != ids.end()) {
        throw runtime_error(path + ": duplicate vertex ID " + to_string(*repeated) + ".");
    }
}

/// Finds the dense index of an original ID, or returns false if it was never declared.
static inline bool findIndex(const vector<uint64_t>& sortedIds, const uint64_t id, uint64_t& index) {
    const auto it = lower_bound(sortedIds.begin(), sortedIds.end(), id);
    if (it == sortedIds.end() || *it != id) {
        return false;
    }
    index = static_cast<uint64_t>(it - sortedIds.begin());
    return true;
}

/// Throws invalid_argument if there are no vertices and runtime_error if the dense indices would not fit in 32 bits.
static inline void requireVertices(const vector<uint64_t>& ids) {
    if (ids.empty()) {
        throw invalid_argument("The graph input declares no vertices.");
    }
    if (ids.size() > numeric_limits<uint32_t>::max()) {
        throw runtime_error("The graph has more vertices than 32-bit dense indices can address.");
    }
}

/// One undirected contact stored as (smaller ID, larger ID).
struct ContactPair {
    uint64_t low;
    uint64_t high;

    bool operator<(const ContactPair& other) const {
        return low != other.low ? low < other.low : high < other.high;
    }

    bool operator==(const ContactPair& other) const {
        return low == other.low && high == other.high;
    }
};

/// Streams the contacts of a sorted run file back in order.
class RunReader {
public:
    explicit RunReader(const filesystem::path& path)
        : in_(path, ios::in | ios::binary), buffer_(kBufferPairs) {
        if (!in_) {
            throw runtime_error("Cannot open temporary run " + path.string() + ".");
        }
    }

    /// Gets the next pair of the run.
    /// <returns>False once the run is exhausted.</returns>
    bool next(ContactPair& pair) {
        if (position_ == count_) {
            in_.read(reinterpret_cast<char*>(buffer_.data()),
                     static_cast<streamsize>(buffer_.size() * sizeof(ContactPair)));
            if (in_.bad()) {
                throw runtime_error("Failed while reading a temporary run.");
            }
            count_ = static_cast<size_t>(in_.gcount()) / sizeof(ContactPair);
            position_ = 0;
            if (count_ == 0) {
                return false;
            }
        }
        pair = buffer_[position_++];
        return true;
    }

private:
    static constexpr size_t kBufferPairs = 1 << 14;
    ifstream in_;
    vector<ContactPair> buffer_;
    size_t position_ = 0;
    size_t count_ = 0;
};

/// Stores sorted contact pairs in memory or in temporary runs that it owns.
class SortedContactRuns {
public:
    /// Sets how many pairs are held in memory before they are written out as a sorted run.
    explicit SortedContactRuns(size_t runPairs = kDefaultRunPairs)
        : runPairs_(runPairs == 0 ? 1 : runPairs) {
        buffer_.reserve(runPairs_);
    }

    SortedContactRuns(const SortedContactRuns&) = delete;
    SortedContactRuns& operator=(const SortedContactRuns&) = delete;

    ~SortedContactRuns() {
        if (!tempDirectory_.empty()) {
            error_code ignored;
            filesystem::remove_all(tempDirectory_, ignored);
        }
    }

    void append(ContactPair pair) {
        buffer_.push_back(pair);
        if (buffer_.size() >= runPairs_) {
            flushRun();
        }
    }

    // Both graph construction passes read the same sorted contacts.
    void finish() {
        if (runs_.empty()) {
            sortBuffer();
        } else {
            flushRun();
        }
    }

    /// Calls onContact(pair) once per distinct contact, in sorted order.
    template <typename ContactHandler>
    void forEachUniqueContact(ContactHandler onContact) const {
        if (runs_.empty()) {
            for (const ContactPair& pair : buffer_) {
                onContact(pair);
            }
            return;
        }

        struct Head {
            ContactPair pair;
            size_t run;
            bool operator>(const Head& other) const { return other.pair < pair; }
        };
        vector<unique_ptr<RunReader>> readers;
        priority_queue<Head, vector<Head>, greater<>> heap;
        for (size_t i = 0; i < runs_.size(); ++i) {
            readers.push_back(make_unique<RunReader>(runs_[i]));
            if (ContactPair first{}; readers[i]->next(first)) {
                heap.push(Head{first, i});
            }
        }

        ContactPair last{0, 0};  // Never a real contact, because low < high for every stored pair.
        while (!heap.empty()) {
            const Head head = heap.top();
            heap.pop();
            if (!(head.pair == last)) {
                onContact(head.pair);
                last = head.pair;
            }
            if (ContactPair following{}; readers[head.run]->next(following)) {
                heap.push(Head{following, head.run});
            }
        }
    }

private:
    static constexpr size_t kDefaultRunPairs = static_cast<size_t>(1) << 22;

    /// Sorts the buffer and removes repeated pairs.
    void sortBuffer() {
        sort(buffer_.begin(), buffer_.end());
        buffer_.erase(unique(buffer_.begin(), buffer_.end()), buffer_.end());
    }

    /// Writes the sorted, de-duplicated buffer to a new run file and empties the buffer.
    void flushRun() {
        if (buffer_.empty()) {
            return;
        }
        sortBuffer();
        if (tempDirectory_.empty()) {
            tempDirectory_ = makeTempDirectory();
        }
        const filesystem::path path = tempDirectory_ / ("run_" + to_string(runs_.size()) + ".bin");
        ofstream out(path, ios::out | ios::binary | ios::trunc);
        out.write(reinterpret_cast<const char*>(buffer_.data()),
                  static_cast<streamsize>(buffer_.size() * sizeof(ContactPair)));
        out.close();
        if (!out) {
            throw runtime_error("Failed while writing temporary run " + path.string() + ".");
        }
        runs_.push_back(path);
        buffer_.clear();
    }

    /// Creates a uniquely named directory for the run files.
    static filesystem::path makeTempDirectory() {
        random_device entropy;
        const filesystem::path base = filesystem::temp_directory_path();
        for (int attempt = 0; attempt < 100; ++attempt) {
            if (const filesystem::path candidate = base / ("sir_graph_runs_" + to_string(entropy()) + to_string(entropy())); filesystem::create_directory(candidate)) {
                return candidate;
            }
        }
        throw runtime_error("Cannot create a temporary directory for sorted runs.");
    }

    size_t runPairs_;
    vector<ContactPair> buffer_;
    vector<filesystem::path> runs_;
    filesystem::path tempDirectory_;
};

/// Converts declared vertex IDs and undirected contacts into compressed sparse row storage.
class UndirectedGraphBuilder {
public:
    UndirectedGraphBuilder() = default;
    explicit UndirectedGraphBuilder(size_t runPairs) : contacts_(runPairs) {}

    void addContact(uint64_t a, uint64_t b) {
        if (a != b) {
            contacts_.append(a < b ? ContactPair{a, b} : ContactPair{b, a});
        }
    }

    ContactGraph build(vector<uint64_t> sortedIds) {
        requireVertices(sortedIds);
        contacts_.finish();

        ContactGraph graph;
        graph.originalId = move(sortedIds);
        graph.vertexCount = graph.originalId.size();
        graph.offsets.assign(graph.vertexCount + 1, 0);

        contacts_.forEachUniqueContact([&](const ContactPair& pair) {
            ++graph.offsets[indexOf(graph.originalId, pair.low) + 1];
            ++graph.offsets[indexOf(graph.originalId, pair.high) + 1];
        });
        for (uint64_t v = 0; v < graph.vertexCount; ++v) {
            graph.maxDegree = max(graph.maxDegree, graph.offsets[v + 1]);
            graph.offsets[v + 1] += graph.offsets[v];
        }

        graph.neighbors.resize(graph.offsets.back());
        vector<uint64_t> cursor(graph.offsets.begin(), graph.offsets.end() - 1);
        // Contacts arrive in (low, high) order, so each neighbor slice is already sorted.
        contacts_.forEachUniqueContact([&](const ContactPair& pair) {
            const uint32_t a = indexOf(graph.originalId, pair.low);
            const uint32_t b = indexOf(graph.originalId, pair.high);
            graph.neighbors[cursor[a]++] = b;
            graph.neighbors[cursor[b]++] = a;
        });
        return graph;
    }

private:
    static uint32_t indexOf(const vector<uint64_t>& ids, uint64_t id) {
        uint64_t index = 0;
        if (!findIndex(ids, id, index)) {
            throw runtime_error("A contact refers to undeclared vertex ID " + to_string(id) + ".");
        }
        return static_cast<uint32_t>(index);
    }

    SortedContactRuns contacts_;
};

/// Reads a profile file and a relationship file into a ContactGraph.
/// Every profile ID (the field before the first tab) becomes a vertex; the other profile fields are ignored.
/// Each relationship row is two tab-separated IDs that must both be profile IDs, and a relationship given in only one direction still makes one contact.
/// Throws runtime_error for duplicate or malformed IDs, malformed rows, or unknown endpoints, and invalid_argument if there are no profiles.
static ContactGraph Read_Profile_And_Relationship_Files(const string& profilesPath, const string& relationshipsPath) {
    vector<uint64_t> ids;
    forEachRow(profilesPath, [&](string_view line, uint64_t row) {
        const size_t tab = line.find('\t');
        uint64_t id = 0;
        if (!parseUnsigned(line.substr(0, tab), id)) {
            throw runtime_error(inputError(profilesPath, row, "malformed vertex ID."));
        }
        ids.push_back(id);
    });
    sortAndRejectDuplicates(ids, profilesPath);
    requireVertices(ids);

    UndirectedGraphBuilder builder;
    forEachRow(relationshipsPath, [&](string_view line, uint64_t row) {
        const size_t tab = line.find('\t');
        uint64_t source = 0;
        uint64_t target = 0;
        if (tab == string_view::npos ||
            !parseUnsigned(line.substr(0, tab), source) ||
            !parseUnsigned(line.substr(tab + 1), target)) {
            throw runtime_error(inputError(relationshipsPath, row, "expected two tab-separated unsigned IDs."));
        }
        if (uint64_t unused = 0; !findIndex(ids, source, unused) || !findIndex(ids, target, unused)) {
            throw runtime_error(inputError(relationshipsPath, row, "endpoint is not a profile ID."));
        }
        builder.addContact(source, target);
    });
    return builder.build(move(ids));
}

/// Reads a weighted adjacency file whose rows look like source=neighbor,weight;neighbor,weight;...
/// A source with nothing after the equals sign is an isolated vertex, and vertex zero is valid.
/// The weights (distances) are checked to be numbers but are not kept; the neighbor IDs define the contacts.
/// Throws runtime_error for malformed rows, repeated source rows, or neighbors without their own row.
static ContactGraph Read_Weighted_Adjacency(const string& path) {
    vector<uint64_t> ids;
    UndirectedGraphBuilder builder;
    forEachRow(path, [&](string_view line, const uint64_t row) {
        const size_t equals = line.find('=');
        uint64_t source = 0;
        if (equals == string_view::npos || !parseUnsigned(line.substr(0, equals), source)) {
            throw runtime_error(inputError(path, row, "expected source=neighbor,weight;..."));
        }
        ids.push_back(source);

        string_view rest = line.substr(equals + 1);
        while (!rest.empty()) {
            const size_t semicolon = rest.find(';');
            const string_view entry = rest.substr(0, semicolon);
            rest = semicolon == string_view::npos ? string_view() : rest.substr(semicolon + 1);

            const size_t comma = entry.find(',');
            uint64_t neighbor = 0;
            if (comma == string_view::npos || !parseUnsigned(entry.substr(0, comma), neighbor)) {
                throw runtime_error(inputError(path, row, "malformed neighbor entry."));
            }
            const string weightText(entry.substr(comma + 1));
            char* end = nullptr;
            const double weight = strtod(weightText.c_str(), &end);
            if (weightText.empty() || end != weightText.c_str() + weightText.size() || !isfinite(weight)) {
                throw runtime_error(inputError(path, row, "malformed weight."));
            }
            builder.addContact(source, neighbor);
        }
    });
    sortAndRejectDuplicates(ids, path);
    requireVertices(ids);
    try {
        return builder.build(move(ids));
    } catch (const runtime_error& e) {
        // The builder reports a neighbor that never got its own source row.
        throw runtime_error(path + ": " + e.what() + " (every neighbor needs a source row)");
    }
}

/// Parses one prepared adjacency row at a time. The first ID declares the vertex
/// and the remaining IDs are its neighbors. Reuse the row buffer across vertices.
template <typename RowHandler>
static void forEachAdjacencyRow(const string& path, RowHandler onRow) {
    vector<uint64_t> rowIds;
    forEachRow(path, [&](string_view line, uint64_t row) {
        rowIds.clear();
        size_t start = line.find_first_not_of(" \t");
        while (start != string_view::npos) {
            const size_t end = line.find_first_of(" \t", start);
            uint64_t id = 0;
            if (!parseUnsigned(line.substr(start, end - start), id)) {
                throw runtime_error(inputError(path, row, "malformed ID."));
            }
            rowIds.push_back(id);
            start = line.find_first_not_of(" \t", end);
        }
        if (rowIds.empty()) {
            throw runtime_error(inputError(path, row, "empty row."));
        }
        onRow(row, rowIds);
    });
}

/// Reads a prepared adjacency file in two passes. Rows and neighbor IDs must be
/// strictly increasing. A row with a single ID declares an isolated vertex.
static ContactGraph Read_Prepared_Adjacency(const string& path) {
    ContactGraph graph;
    auto& ids = graph.originalId;
    graph.offsets.push_back(0);
    forEachAdjacencyRow(path, [&](uint64_t row, const vector<uint64_t>& rowIds) {
        const uint64_t source = rowIds.front();
        if (!ids.empty() && source <= ids.back()) {
            throw runtime_error(inputError(path, row, "vertex IDs must be strictly increasing."));
        }
        ids.push_back(source);
        const uint64_t degree = rowIds.size() - 1;
        graph.maxDegree = max(graph.maxDegree, degree);
        graph.offsets.push_back(graph.offsets.back() + degree);
    });
    requireVertices(ids);
    graph.vertexCount = ids.size();

    graph.neighbors.resize(graph.offsets.back());
    uint64_t v = 0;
    forEachAdjacencyRow(path, [&](uint64_t row, const vector<uint64_t>& rowIds) {
        if (v >= ids.size() || rowIds.front() != ids[v] ||
            rowIds.size() - 1 != graph.offsets[v + 1] - graph.offsets[v]) {
            throw runtime_error(inputError(path, row, "the file changed while it was being read."));
        }
        uint64_t slot = graph.offsets[v];
        for (size_t j = 1; j < rowIds.size(); ++j) {
            const uint64_t id = rowIds[j];
            uint64_t index = 0;
            if (id == ids[v]) {
                throw runtime_error(inputError(path, row, "self-loop."));
            }
            if (!findIndex(ids, id, index)) {
                throw runtime_error(inputError(path, row, "neighbor " + to_string(id) + " is not a declared vertex."));
            }
            if (j > 1 && id <= rowIds[j - 1]) {
                throw runtime_error(inputError(path, row, "neighbors must be strictly increasing."));
            }
            graph.neighbors[slot++] = static_cast<uint32_t>(index);
        }
        ++v;
    });
    if (v != ids.size()) {
        throw runtime_error(path + ": the file changed while it was being read.");
    }

    // Every contact must appear in both endpoints' slices; the slices are sorted, so use binary search.
    for (uint64_t a = 0; a < graph.vertexCount; ++a) {
        for (uint32_t b : graph.neighborsOf(a)) {
            const auto neighbors = graph.neighborsOf(b);
            if (!binary_search(neighbors.begin(), neighbors.end(), static_cast<uint32_t>(a))) {
                throw runtime_error(path + ": contact " + to_string(ids[a]) + "-" + to_string(ids[b]) +
                                    " is missing its reverse.");
            }
        }
    }
    return graph;
}

#endif  // GRAPH_INPUT_CPP
