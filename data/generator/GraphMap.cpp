// <copyright file="GraphMap.cpp" company="SIR-DiseaseModel">
//     CSS534 Team 5 - SIR Epidemic Disease Model.
// </copyright>
// <summary>
//     Implements the synthetic social-network generator used by GraphGen.
// </summary>

#include "GraphMap.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <numeric>
#include <stdexcept>

namespace {
// Shape parameters, chosen to resemble Pokec: about 18.8 edges per node on
// average, about 12% of nodes without outgoing edges, and a maximum out-degree
// in the thousands.

/// <summary>The probability that a node has no outgoing edges.</summary>
constexpr double NO_OUT_EDGES_PROB = 0.12;

/// <summary>The mean of the logarithm of the out-degree.</summary>
constexpr double LOG_MEAN = 2.458;

/// <summary>The standard deviation of the logarithm of the out-degree.</summary>
constexpr double LOG_SIGMA = 1.1;

/// <summary>The exponent that concentrates link targets on a few popular nodes. Larger is more skewed.</summary>
constexpr double TARGET_SKEW = 2.0;

/// <summary>The number of target draws allowed per wanted edge before giving up on duplicates.</summary>
constexpr int MAX_TRIES_FACTOR = 20;

/// <summary>The regions a profile can belong to.</summary>
constexpr const char* REGIONS[] = {
    "bratislavsky kraj", "trnavsky kraj", "trenciansky kraj", "nitriansky kraj",
    "zilinsky kraj", "banskobystricky kraj", "presovsky kraj", "kosicky kraj" };

/// <summary>The number of entries in <see cref="REGIONS"/>.</summary>
constexpr int N_REGIONS = static_cast<int>( std::size( REGIONS ) );

/// <summary>Computes the largest out-degree allowed, a quarter of the graph, which keeps tiny graphs sparse.</summary>
/// <param name="nNodes">The total number of nodes in the graph.</param>
/// <returns>The maximum out-degree, at least 1.</returns>
int64_t maxDegreeFor( int64_t nNodes ) {
    return std::max<int64_t>( 1, nNodes / 4 );
}

/// <summary>
/// Finds a multiplier coprime with the node count, so that
/// rank -> (rank * multiplier) % nNodes is a permutation of 0..nNodes-1.
/// </summary>
/// <param name="nNodes">The total number of nodes in the graph.</param>
/// <returns>The smallest coprime value starting from a large constant.</returns>
uint64_t coprimeMultiplier( int64_t nNodes ) {
    uint64_t multiplier = 2654435761ULL;
    while ( std::gcd( multiplier, static_cast<uint64_t>( nNodes ) ) != 1 )
        multiplier++;
    return multiplier;
}

/// <summary>Formats three integers with a printf-style pattern.</summary>
/// <param name="pattern">The pattern, containing exactly three integer conversions.</param>
/// <param name="a">The first value.</param>
/// <param name="b">The second value.</param>
/// <param name="c">The third value.</param>
/// <returns>The formatted text.</returns>
std::string formatDate( const char* pattern, int a, int b, int c ) {
    char buffer[64];
    std::snprintf( buffer, sizeof buffer, pattern, a, b, c );
    return buffer;
}
}

GraphMap::GraphMap( int64_t n, uint64_t seed )
    : nNodes( n ), rng( seed ), unit( 0.0, 1.0 ), degreeDist( LOG_MEAN, LOG_SIGMA ) {
    if ( nNodes < 2 )
        throw std::invalid_argument( "need at least 2 nodes" );
    maxDegree  = maxDegreeFor( nNodes );
    multiplier = coprimeMultiplier( nNodes );
}

// ---- neighbors ----

void GraphMap::nextNeighbors( int64_t nodeId, std::vector<int64_t>& neighbors ) {
    neighbors.clear( );
    if ( !hasOutgoingEdges( ) )
        return;

    int64_t degree = drawDegree( );
    chosen.clear( );
    for ( int64_t tries = 0;
          static_cast<int64_t>( neighbors.size( ) ) < degree && tries < MAX_TRIES_FACTOR * degree;
          tries++ ) {
        int64_t target = drawTarget( );
        if ( target == nodeId || !chosen.insert( target ).second )
            continue;   // self-link or duplicate
        neighbors.push_back( target );
    }
}

double GraphMap::nextUnit( ) {
    return unit( rng );
}

bool GraphMap::hasOutgoingEdges( ) {
    return nextUnit( ) >= NO_OUT_EDGES_PROB;
}

int64_t GraphMap::drawDegree( ) {
    return std::clamp<int64_t>( std::llround( degreeDist( rng ) ), 1, maxDegree );
}

int64_t GraphMap::drawTarget( ) {
    const auto rank = static_cast<uint64_t>( static_cast<double>( nNodes ) * std::pow( nextUnit( ), TARGET_SKEW ) );
    return popularityRankToNode( std::min<uint64_t>( rank, nNodes - 1 ) );
}

int64_t GraphMap::popularityRankToNode( uint64_t rank ) const {
    return static_cast<int64_t>( ( rank * multiplier ) % static_cast<uint64_t>( nNodes ) ) + 1;
}

// ---- profile ----

int GraphMap::randomInt( int low, int high ) {
    return std::uniform_int_distribution<int>( low, high )( rng );
}

std::string GraphMap::profile( int64_t nodeId ) {
    int completion = randomInt( 0, 100 );
    int gender     = randomInt( 0, 1 );
    const char* region = REGIONS[randomInt( 0, N_REGIONS - 1 )];
    int loginDay = randomInt( 1, 28 ), loginHour = randomInt( 0, 23 ), loginMinute = randomInt( 0, 59 );
    int regYear = randomInt( 2004, 2012 ), regMonth = randomInt( 1, 12 ), regDay = randomInt( 1, 28 );
    int age = randomInt( 14, 63 );

    std::string line = std::to_string( nodeId ) + "\t1\t" + std::to_string( completion ) + "\t"
                     + std::to_string( gender ) + "\t" + region + "\t"
                     + formatDate( "2012-05-%02d %02d:%02d:00.0", loginDay, loginHour, loginMinute ) + "\t"
                     + formatDate( "%04d-%02d-%02d 00:00:00.0", regYear, regMonth, regDay ) + "\t"
                     + std::to_string( age );
    return line;
}
