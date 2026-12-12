/*
 * MASS C++ Software License
 * © 2014-2026 University of Washington
 * 
 * EdgeListParser.cpp - Implementation of edge list parser
 */

#include "EdgeListParser.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <unistd.h>
#include <unordered_map>
#include <unordered_set>

namespace mass {
namespace graph {

// -----------------------------------------------------------------
// dedupAdajcency - prevents duplicate edges in graph loading
// -----------------------------------------------------------------

namespace {

    void dedupAdjacency(IndexedAdjacency& ia, int partitionId) {
        for (size_t lo = 0; lo < ia.adjacency.size(); lo++) {
            auto& v = ia.adjacency[lo];
            const int self = ia.globalFromLocal(partitionId, (int)lo);

            std::sort(v.begin(), v.end(),
                      [](const auto& a, const auto& b) { return a.targetIndex < b.targetIndex; });
            v.erase(std::unique(v.begin(), v.end(),
                      [](const auto& a, const auto& b) { return a.targetIndex == b.targetIndex; }),
                    v.end());
            v.erase(std::remove_if(v.begin(), v.end(),
                      [self](const auto& e) { return e.targetIndex == self; }),
                    v.end());
        }
    }

}


// ─────────────────────────────────────────────
// parse() — full topology construction
// ─────────────────────────────────────────────

GraphTopology EdgeListParser::parse(const std::string& filepath) {
    GraphTopology topology(directed_);

    std::ifstream file(filepath);
    if (!file.is_open()) {
        throw std::runtime_error("Cannot open file: " + filepath);
    }

    std::unordered_map<std::string, int> idMap;
    int nextId = 0;

    auto mapStringToId = [&](const std::string& s) -> int {
        auto it = idMap.find(s);
        if (it != idMap.end()) return it->second;
        int id = nextId++;
        idMap[s] = id;
        return id;
    };

    std::string line;
    while (std::getline(file, line)) {
        if (line.empty()) continue;

        size_t firstNonSpace = line.find_first_not_of(" \t");
        if (firstNonSpace == std::string::npos) continue;
        if (line[firstNonSpace] == '#' || line[firstNonSpace] == '%') continue;

        auto fields = splitLine(line);
        if (fields.size() < 2) continue;

        const std::string& sourceStr = fields[0];
        const std::string& targetStr = fields[1];
        double weight = 1.0;
        if (fields.size() >= 3) {
            try { weight = std::stod(fields[2]); }
            catch (...) { /* keep default */ }
        }

        int srcId = mapStringToId(sourceStr);
        int tgtId = mapStringToId(targetStr);

        topology.addVertex(srcId, sourceStr);
        topology.addVertex(tgtId, targetStr);
        topology.addEdge(srcId, tgtId, weight);
    }

    return topology;
}

std::vector<std::string> EdgeListParser::splitLine(const std::string& line) const {
    std::vector<std::string> fields;

    if (delimiter_ == '\0') {
        std::istringstream iss(line);
        std::string field;
        while (iss >> field) {
            fields.push_back(field);
        }
    } else {
        std::istringstream iss(line);
        std::string field;
        while (std::getline(iss, field, delimiter_)) {
            size_t start = field.find_first_not_of(" \t");
            size_t end = field.find_last_not_of(" \t");
            if (start != std::string::npos) {
                fields.push_back(field.substr(start, end - start + 1));
            }
        }
    }

    return fields;
}

// ─────────────────────────────────────────────
// Integer-direct line parser
// ─────────────────────────────────────────────

bool EdgeListParser::parseIntegerEdgeLine(const std::string& line,
                                           int& src, int& dst, double& weight) const {
    const char* p = line.c_str();
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '\0' || *p == '#' || *p == '%' || *p == '\n') return false;

    char* end;
    long lsrc = std::strtol(p, &end, 10);
    if (end == p) return false;

    p = end;
    if (delimiter_ != '\0') {
        while (*p == ' ' || *p == '\t' || *p == delimiter_) p++;
    } else {
        while (*p == ' ' || *p == '\t' || *p == ',') p++;
    }

    long ldst = std::strtol(p, &end, 10);
    if (end == p) return false;

    src = static_cast<int>(lsrc);
    dst = static_cast<int>(ldst);

    p = end;
    if (delimiter_ != '\0') {
        while (*p == ' ' || *p == '\t' || *p == delimiter_) p++;
    } else {
        while (*p == ' ' || *p == '\t' || *p == ',') p++;
    }

    if (*p != '\0' && *p != '#' && *p != '%' && *p != '\n' && *p != '\r') {
        double w = std::strtod(p, &end);
        weight = (end != p) ? w : 1.0;
    } else {
        weight = 1.0;
    }
    return true;
}

// ─────────────────────────────────────────────
// scanIntegers() — Pass 1: gather stats
// ─────────────────────────────────────────────

GraphStats EdgeListParser::scanIntegers(const std::string& filepath,
                                         bool directed) {
    directed_ = directed;
    GraphStats stats;
    stats.directed = directed;

    std::ifstream file(filepath);
    if (!file.is_open()) {
        throw std::runtime_error("Cannot open graph file: " + filepath);
    }

    // Distinct-id tracking: a growable bitmap for ids in [0, BITMAP_ID_CAP)
    // (~1/32 the memory of an unordered_set and hash-free), plus a small
    // overflow set for negative or pathologically large ids.
    constexpr int BITMAP_ID_CAP = 1 << 28;     // 256M ids = 32 MB ceiling
    std::vector<uint64_t> seenBits;
    std::unordered_set<int> seenOverflow;

    auto markSeen = [&](int id) {
        if (id >= 0 && id < BITMAP_ID_CAP) {
            size_t word = static_cast<size_t>(id) >> 6;
            if (word >= seenBits.size()) {
                size_t newSize = seenBits.empty() ? 1024 : seenBits.size();
                while (newSize <= word) newSize *= 2;
                seenBits.resize(newSize, 0);
            }
            seenBits[word] |= (uint64_t(1) << (id & 63));
        } else {
            seenOverflow.insert(id);
        }
    };

    // Optimistic degree collection (B2d): valid only if the file turns out
    // to be dense and zero-based (identity mapping, the common SNAP case).
    // Abandoned if ids exceed the cap, keeping transient memory bounded.
    constexpr int DEGREE_ID_CAP = 1 << 24;     // 16M ids = 64 MB ceiling
    std::vector<uint32_t> degreeByFileId;
    bool collectDegrees = true;

    auto bumpDegree = [&](int id) {
        if (!collectDegrees) return;
        if (id < 0 || id >= DEGREE_ID_CAP) {
            collectDegrees = false;
            degreeByFileId.clear();
            degreeByFileId.shrink_to_fit();
            return;
        }
        if (id >= (int)degreeByFileId.size()) {
            size_t newSize = degreeByFileId.empty() ? 1024 : degreeByFileId.size();
            while (newSize <= (size_t)id) newSize *= 2;
            degreeByFileId.resize(newSize, 0);
        }
        degreeByFileId[id]++;
    };

    std::string line;
    int src, dst;
    double weight;

    while (std::getline(file, line)) {
        if (!parseIntegerEdgeLine(line, src, dst, weight)) continue;

        markSeen(src);
        markSeen(dst);
        stats.edgeCount++;

        // Mirrors buildPartition: src always stores the edge; dst stores
        // the reverse only for undirected non-self-loop edges.
        bumpDegree(src);
        if (!directed && src != dst) bumpDegree(dst);

        if (src > stats.maxId) stats.maxId = src;
        if (dst > stats.maxId) stats.maxId = dst;
        if (src < stats.minId) stats.minId = src;
        if (dst < stats.minId) stats.minId = dst;
    }

    int distinctInBitmap = 0;
    for (uint64_t w : seenBits) distinctInBitmap += __builtin_popcountll(w);

    stats.vertexCount = distinctInBitmap + (int)seenOverflow.size();
    stats.zeroBased = (stats.minId == 0);
    stats.dense = (stats.vertexCount == stats.maxId - stats.minId + 1);

    if (!stats.zeroBased || !stats.dense) {
        // Build the remap in ascending id order: negatives, bitmap range,
        // then overflow ids >= BITMAP_ID_CAP.
        std::vector<int> lowIds, highIds;
        for (int id : seenOverflow) {
            (id < 0 ? lowIds : highIds).push_back(id);
        }
        std::sort(lowIds.begin(), lowIds.end());
        std::sort(highIds.begin(), highIds.end());

        int64_t span = (int64_t)stats.maxId - stats.minId + 1;
        bool useFlatTable = lowIds.empty() && highIds.empty() &&
            span <= std::max<int64_t>((int64_t)stats.vertexCount * 16, 4096);

        int next = 0;
        if (useFlatTable) {
            stats.remapTable.assign(span, -1);
            for (size_t w = 0; w < seenBits.size(); w++) {
                uint64_t bits = seenBits[w];
                while (bits) {
                    int bit = __builtin_ctzll(bits);
                    int id = (int)(w * 64 + bit);
                    stats.remapTable[id - stats.minId] = next++;
                    bits &= bits - 1;
                }
            }
        } else {
            stats.idRemap.reserve(stats.vertexCount);
            for (int id : lowIds) stats.idRemap[id] = next++;
            for (size_t w = 0; w < seenBits.size(); w++) {
                uint64_t bits = seenBits[w];
                while (bits) {
                    int bit = __builtin_ctzll(bits);
                    int id = (int)(w * 64 + bit);
                    stats.idRemap[id] = next++;
                    bits &= bits - 1;
                }
            }
            for (int id : highIds) stats.idRemap[id] = next++;
        }

        // Degrees were keyed by file id; only an identity mapping makes
        // them valid as global-index degrees.
        collectDegrees = false;
        degreeByFileId.clear();
    }

    if (collectDegrees && stats.zeroBased && stats.dense &&
        stats.vertexCount > 0) {
        // Identity mapping holds: ids are exactly [0, vertexCount).
        // resize pads pure-sink vertices (never a source) with zero.
        degreeByFileId.resize(stats.vertexCount, 0);
        stats.degrees = std::move(degreeByFileId);
    }

    return stats;
}

// ─────────────────────────────────────────────
// buildPartition() — Pass 2: build one partition
// ─────────────────────────────────────────────

IndexedAdjacency EdgeListParser::buildPartition(
    const std::string& filepath,
    bool directed,
    int partitionId,
    int numPartitions,
    const GraphStats& stats,
    PartitionScheme scheme,
    std::set<int>* symmetricNeighborsOut) {

    IndexedAdjacency ia;
    ia.routing.vertexCount = stats.vertexCount;
    ia.routing.scheme = scheme;
    ia.directed = directed;
    ia.partitionId = partitionId;
    ia.totalPartitions = numPartitions;

    int lc = ia.localVertexCount(partitionId);
    ia.adjacency.resize(lc);

    // B2d: presize adjacency vectors from pass-1 degree counts.
    if (!stats.degrees.empty()) {
        for (int lo = 0; lo < lc; lo++) {
            int g = ia.globalFromLocal(partitionId, lo);
            if (g >= 0 && g < (int)stats.degrees.size() && stats.degrees[g] > 0)
                ia.adjacency[lo].reserve(stats.degrees[g]);
        }
    }

    std::ifstream file(filepath);
    if (!file.is_open()) {
        throw std::runtime_error("Cannot open graph file: " + filepath);
    }

    std::string line;
    int src, dst;
    double weight;

    while (std::getline(file, line)) {
        if (!parseIntegerEdgeLine(line, src, dst, weight)) continue;

        int srcGlobal = stats.toGlobalIndex(src);
        int dstGlobal = stats.toGlobalIndex(dst);

        if (ia.ownerRank(srcGlobal) == partitionId) {
            int lo = ia.localOffset(srcGlobal);
            ia.adjacency[lo].emplace_back(dstGlobal, weight);
        }

        if (!directed && src != dst && ia.ownerRank(dstGlobal) == partitionId) {
            int lo = ia.localOffset(dstGlobal);
            ia.adjacency[lo].emplace_back(srcGlobal, weight);
        }

        // Worker-local loading: derive this rank's symmetric neighbor set
        // from the same scan.  Any cross-rank edge touching partitionId
        // contributes the opposite rank, regardless of direction.
        if (symmetricNeighborsOut != nullptr) {
            int srcRank = ia.ownerRank(srcGlobal);
            int dstRank = ia.ownerRank(dstGlobal);
            if (srcRank != dstRank) {
                if (srcRank == partitionId)
                    symmetricNeighborsOut->insert(dstRank);
                else if (dstRank == partitionId)
                    symmetricNeighborsOut->insert(srcRank);
            }
        }
    }

    dedupAdjacency(ia, partitionId);
    return ia;
}

// ─────────────────────────────────────────────
// buildPartitionsStreaming() — single scan, binary spill buckets
// ─────────────────────────────────────────────

namespace {

#pragma pack(push, 1)
struct SpillRecord {
    int32_t target;     // local vertex's globalIndex
    int32_t neighbor;   // neighbor's globalIndex
    double weight;
};
#pragma pack(pop)

} // namespace

bool EdgeListParser::buildPartitionsStreaming(
    const std::string& filepath,
    bool directed,
    int numPartitions,
    const GraphStats& stats,
    PartitionScheme scheme,
    std::vector<std::set<int>>& symmetricSetsOut,
    const std::function<void(int rank, IndexedAdjacency&&)>& emit) {

    GraphRouting routing;
    routing.vertexCount = stats.vertexCount;
    routing.scheme = scheme;

    symmetricSetsOut.assign(numPartitions, {});

    // Spill files live next to nothing the workers see — node-local tmp.
    std::string spillBase = "/tmp/mass_spill_" +
        std::to_string(::getpid()) + "_";

    {
        std::ifstream file(filepath);
        if (!file.is_open()) {
            throw std::runtime_error("Cannot open graph file: " + filepath);
        }

        std::vector<std::ofstream> spills(numPartitions);
        for (int r = 0; r < numPartitions; r++) {
            spills[r].open(spillBase + std::to_string(r),
                           std::ios::binary | std::ios::trunc);
            if (!spills[r].is_open()) {
                for (int k = 0; k < r; k++) {
                    spills[k].close();
                    std::remove((spillBase + std::to_string(k)).c_str());
                }
                return false;   // caller falls back to per-rank scans
            }
        }

        std::string line;
        int src, dst;
        double weight;
        SpillRecord rec;

        while (std::getline(file, line)) {
            if (!parseIntegerEdgeLine(line, src, dst, weight)) continue;

            int srcGlobal = stats.toGlobalIndex(src);
            int dstGlobal = stats.toGlobalIndex(dst);
            int srcRank = routing.ownerRank(srcGlobal, numPartitions);
            int dstRank = routing.ownerRank(dstGlobal, numPartitions);

            rec.target = srcGlobal;
            rec.neighbor = dstGlobal;
            rec.weight = weight;
            spills[srcRank].write(reinterpret_cast<const char*>(&rec),
                                  sizeof(rec));

            if (!directed && src != dst) {
                rec.target = dstGlobal;
                rec.neighbor = srcGlobal;
                spills[dstRank].write(reinterpret_cast<const char*>(&rec),
                                      sizeof(rec));
            }

            if (srcRank != dstRank) {
                symmetricSetsOut[srcRank].insert(dstRank);
                symmetricSetsOut[dstRank].insert(srcRank);
            }
        }
    }   // spill streams flushed + closed

    // Build, hand off, and free one partition at a time.
    for (int r = 0; r < numPartitions; r++) {
        std::string spillPath = spillBase + std::to_string(r);

        IndexedAdjacency ia;
        ia.routing = routing;
        ia.directed = directed;
        ia.partitionId = r;
        ia.totalPartitions = numPartitions;

        int lc = ia.localVertexCount(r);
        ia.adjacency.resize(lc);

        if (!stats.degrees.empty()) {
            for (int lo = 0; lo < lc; lo++) {
                int g = ia.globalFromLocal(r, lo);
                if (g >= 0 && g < (int)stats.degrees.size() &&
                    stats.degrees[g] > 0)
                    ia.adjacency[lo].reserve(stats.degrees[g]);
            }
        }

        {
            std::ifstream spill(spillPath, std::ios::binary);
            SpillRecord rec;
            while (spill.read(reinterpret_cast<char*>(&rec), sizeof(rec))) {
                int lo = ia.localOffset(rec.target);
                if (lo >= 0 && lo < lc)
                    ia.adjacency[lo].emplace_back(rec.neighbor, rec.weight);
            }
        }
        std::remove(spillPath.c_str());

	dedupAdjacency(ia, r);

        emit(r, std::move(ia));
    }

    return true;
}

} // namespace graph
} // namespace mass
