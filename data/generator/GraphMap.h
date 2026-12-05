// <copyright file="GraphMap.h" company="SIR-DiseaseModel">
//     CSS534 Team 5 - SIR Epidemic Disease Model.
// </copyright>
// <summary>
//     Declares the synthetic social-network generator used by GraphGen.
// </summary>

#ifndef GRAPHMAP_H
#define GRAPHMAP_H

#include <cstdint>
#include <random>
#include <string>
#include <unordered_set>
#include <vector>

/// <summary>
/// Generates a synthetic social network shaped like the Pokec dataset.
/// </summary>
/// <remarks>
/// Nodes are numbered 1..nNodes and must be requested in order. Each node gets
/// a (possibly empty) list of outgoing neighbors and a profile line. Memory use
/// does not depend on the graph size, so very large graphs can be generated.
/// The same node count and seed always produce the same graph.
/// </remarks>
class GraphMap {
public:
    /// <summary>
    /// Initializes a new instance of the <see cref="GraphMap"/> class.
    /// </summary>
    /// <param name="nNodes">The total number of nodes in the graph. Must be at least 2.</param>
    /// <param name="seed">The seed of the random number generator.</param>
    /// <exception cref="std::invalid_argument">Thrown when <paramref name="nNodes"/> is less than 2.</exception>
    GraphMap( int64_t nNodes, uint64_t seed );

    /// <summary>
    /// Generates the outgoing neighbors of the next node.
    /// </summary>
    /// <param name="nodeId">The node whose neighbors are generated, between 1 and nNodes.</param>
    /// <param name="neighbors">
    /// Receives the distinct target node ids. Its previous contents are discarded.
    /// It is empty for nodes without outgoing edges. It never contains <paramref name="nodeId"/>.
    /// </param>
    void nextNeighbors( int64_t nodeId, std::vector<int64_t>& neighbors );

    /// <summary>
    /// Generates the profile of a node.
    /// </summary>
    /// <param name="nodeId">The node whose profile is generated.</param>
    /// <returns>
    /// One tab-separated line without a trailing newline, holding: user id, public flag,
    /// completion percentage, gender, region, last login, registration date and age.
    /// </returns>
    std::string profile( int64_t nodeId );

private:
    /// <summary>Decides whether the current node has any outgoing edges.</summary>
    /// <returns><c>true</c> for about 88% of nodes; otherwise <c>false</c>.</returns>
    bool hasOutgoingEdges( );

    /// <summary>Draws a heavy-tailed (log-normal) out-degree.</summary>
    /// <returns>A degree between 1 and <see cref="maxDegree"/>.</returns>
    int64_t drawDegree( );

    /// <summary>Draws a link target, favoring a small set of popular nodes.</summary>
    /// <returns>A node id between 1 and nNodes.</returns>
    int64_t drawTarget( );

    /// <summary>Maps a popularity rank to a node id, spreading popular nodes over the id range.</summary>
    /// <param name="rank">The popularity rank, between 0 (most popular) and nNodes - 1.</param>
    /// <returns>The node id, between 1 and nNodes.</returns>
    int64_t popularityRankToNode( uint64_t rank ) const;

    /// <summary>Draws a uniform random number.</summary>
    /// <returns>A value in the range [0, 1).</returns>
    double nextUnit( );

    /// <summary>Draws a uniform random integer.</summary>
    /// <param name="low">The smallest value that can be returned.</param>
    /// <param name="high">The largest value that can be returned.</param>
    /// <returns>A value in the range [low, high].</returns>
    int randomInt( int low, int high );

    /// <summary>The total number of nodes in the graph.</summary>
    int64_t nNodes;

    /// <summary>The largest out-degree a node may have.</summary>
    int64_t maxDegree;

    /// <summary>The multiplier of the rank-to-node permutation. Coprime with <see cref="nNodes"/>.</summary>
    uint64_t multiplier;

    /// <summary>The random number generator shared by neighbor and profile generation.</summary>
    std::mt19937_64 rng;

    /// <summary>The uniform distribution behind <see cref="nextUnit"/>.</summary>
    std::uniform_real_distribution<double> unit;

    /// <summary>The distribution of out-degrees.</summary>
    std::lognormal_distribution<double> degreeDist;

    /// <summary>Scratch set used to avoid duplicate targets within one node.</summary>
    std::unordered_set<int64_t> chosen;
};

#endif
