// <copyright file="GraphGen.cpp" company="SIR-DiseaseModel">
//     CSS534 Team 5 - SIR Epidemic Disease Model.
// </copyright>
// <summary>
//     Entry point of the graph generator. Asks for a node count and writes a
//     Pokec-style relationships, profiles, and prepared adjacency into data/synthetic/<nodes>/.
// </summary>

#include "GraphMap.h"
#include "../../sequential/graph_input.cpp"

#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {
/// <summary>The seed of the random number generator. Fixed, so a node count always gives the same graph.</summary>
constexpr uint64_t SEED = 0;

/// <summary>The smallest graph for which progress is reported.</summary>
constexpr int64_t PROGRESS_MIN_NODES = 1000000;

/// <summary>Prints the command-line usage text.</summary>
void printUsage( ) {
    std::cout << "usage: GraphGen [#nodes [outputDir]]\n"
              << "  writes <#nodes>_relationships.txt, <#nodes>_profiles.txt, and <#nodes>.adj\n"
              << "  into outputDir (default: the project's data/synthetic/<#nodes>/)" << std::endl;
}

/// <summary>Parses a node count, tolerating thousands separators such as "50,000,000" or "5_000".</summary>
/// <param name="text">The text to parse.</param>
/// <returns>The node count.</returns>
int64_t parseNodeCount( const std::string& text ) {
    std::string digits;
    for (const char c : text )
        if ( c != ',' && c != '_' && c != ' ' )
            digits += c;
    size_t used = 0;
    const long long value = std::stoll( digits, &used );
    if ( used != digits.size( ) || value < 2 )
        throw std::invalid_argument( "node count must be an integer >= 2" );
    if ( value > std::numeric_limits<uint32_t>::max( ) )
        throw std::invalid_argument( "node count exceeds the prepared graph reader's 32-bit vertex limit" );
    return value;
}

/// <summary>Asks the user to type the number of nodes.</summary>
/// <returns>The text the user entered.</returns>
/// <exception cref="std::runtime_error">Thrown when no input is available.</exception>
std::string promptForNodeCount( ) {
    std::cout << "Enter the desired number of nodes: " << std::flush;
    std::string input;
    if ( !std::getline( std::cin, input ) )
        throw std::runtime_error( "no node count entered" );
    return input;
}

/// <summary>
/// Finds the project's data/synthetic directory by walking up from the current
/// directory, so the output lands in the project wherever the program is run from.
/// </summary>
/// <returns>The path of the data/synthetic directory.</returns>
fs::path findDefaultOutputDir( ) {
    for ( fs::path dir = fs::current_path( ); ; dir = dir.parent_path( ) ) {
        fs::path candidate = dir / "data" / "synthetic";
        if ( fs::is_directory( candidate ) )
            return candidate;
        if ( dir == dir.root_path( ) )
            throw std::runtime_error( "cannot find data/synthetic/ above the current directory; "
                                      "pass an output directory as the second argument" );
    }
}

/// <summary>Builds the path of an output file, named after the node count (for example 500_profiles.txt).</summary>
/// <param name="dir">The output directory.</param>
/// <param name="nNodes">The number of nodes in the graph.</param>
/// <param name="kind">The kind of file, "relationships" or "profiles".</param>
/// <returns>The path of the file.</returns>
fs::path outputPath( const fs::path& dir, int64_t nNodes, const std::string& kind ) {
    return dir / ( std::to_string( nNodes ) + "_" + kind + ".txt" );
}

/// <summary>Opens an output file for writing.</summary>
/// <param name="stream">The stream to open.</param>
/// <param name="path">The file to open.</param>
void openOrThrow( std::ofstream& stream, const fs::path& path ) {
    stream.open( path );
    if ( !stream )
        throw std::ios_base::failure( "cannot open " + path.string( ) );
}

// Build beside the destinations so incomplete files are never published.
struct OutputStaging {
    fs::path dir;

    explicit OutputStaging( const fs::path& outputDir ) {
        std::random_device entropy;
        for ( int attempt = 0; attempt < 100; ++attempt ) {
            dir = outputDir / ( ".graphgen-" + std::to_string( entropy( ) ) );
            if ( fs::create_directory( dir ) )
                return;
        }
        throw std::runtime_error( "cannot create temporary output directory in " + outputDir.string( ) );
    }

    ~OutputStaging( ) {
        std::error_code ignored;
        fs::remove_all( dir, ignored );
    }
};

/// <summary>Prints "N% done" to standard error every 5% for large graphs.</summary>
/// <param name="nodeId">The node that was just written.</param>
/// <param name="nNodes">The total number of nodes in the graph.</param>
void reportProgress( int64_t nodeId, int64_t nNodes ) {
    if ( nNodes < PROGRESS_MIN_NODES )
        return;
    int64_t step = nNodes / 20;
    if ( step > 0 && nodeId % step == 0 )
        std::cerr << "  " << ( nodeId * 100 / nNodes ) << "% of nodes generated\n";
}

/// <summary>Writes directed relationships, profiles, and sorted undirected adjacency rows.</summary>
/// <param name="nNodes">The number of nodes to generate.</param>
/// <param name="relationships">The open relationships file.</param>
/// <param name="profiles">The open profiles file.</param>
/// <param name="adjacency">The open prepared adjacency file.</param>
/// <returns>The number of edges written.</returns>
int64_t generateGraph( int64_t nNodes, std::ofstream& relationships, std::ofstream& profiles,
                       std::ofstream& adjacency ) {
    GraphMap graph( nNodes, SEED );
    UndirectedGraphBuilder contacts;
    std::vector<int64_t> neighbors;
    int64_t nEdges = 0;

    for ( int64_t id = 1; id <= nNodes; id++ ) {
        graph.nextNeighbors( id, neighbors );
        for ( int64_t target : neighbors ) {
            relationships << id << '\t' << target << '\n';
            contacts.addContact( id, target );
        }
        profiles << graph.profile( id ) << '\n';

        nEdges += static_cast<int64_t>( neighbors.size( ) );
        reportProgress( id, nNodes );
    }
    // Include all profile IDs, even vertices with no incident relationships.
    if ( nNodes >= PROGRESS_MIN_NODES )
        std::cerr << "Preparing adjacency lists...\n";
    std::vector<uint64_t> ids( static_cast<size_t>( nNodes ) );
    std::iota( ids.begin( ), ids.end( ), uint64_t{1} );
    Write_Prepared_Adjacency( contacts.build( std::move( ids ) ), adjacency );
    return nEdges;
}
}

/// <summary>The program entry point.</summary>
/// <param name="argc">The number of command-line arguments.</param>
/// <param name="argv">The arguments: an optional node count, then an optional output directory.</param>
/// <returns>0 on success, 1 on an error, 255 when the usage text was printed.</returns>
int main( int argc, char* argv[] ) {
    if ( argc > 3 ) {
        printUsage( );
        return 255;
    }

    try {
        int64_t nNodes = parseNodeCount( argc >= 2 ? std::string( argv[1] ) : promptForNodeCount( ) );
        fs::path outputDir = ( argc >= 3 ) ? fs::path( argv[2] ) : findDefaultOutputDir( ) / std::to_string( nNodes );
        fs::create_directories( outputDir );

        fs::path relationshipsPath = outputPath( outputDir, nNodes, "relationships" );
        fs::path profilesPath      = outputPath( outputDir, nNodes, "profiles" );
        fs::path adjacencyPath     = outputDir / ( std::to_string( nNodes ) + ".adj" );
        OutputStaging staging( outputDir );
        std::ofstream relationships, profiles, adjacency;
        openOrThrow( relationships, staging.dir / relationshipsPath.filename( ) );
        openOrThrow( profiles, staging.dir / profilesPath.filename( ) );
        openOrThrow( adjacency, staging.dir / adjacencyPath.filename( ) );

        int64_t nEdges = generateGraph( nNodes, relationships, profiles, adjacency );

        relationships.close( );
        profiles.close( );
        adjacency.close( );
        if ( !relationships || !profiles || !adjacency )
            throw std::ios_base::failure( "error while writing output (disk full?)" );

        for ( const auto& path : { relationshipsPath, profilesPath, adjacencyPath } )
            fs::rename( staging.dir / path.filename( ), path );
        std::cout << "nodes = " << nNodes << ", edges = " << nEdges << "\n"
                  << "file: " << relationshipsPath.string( ) << " was created\n"
                  << "file: " << profilesPath.string( ) << " was created\n"
                  << "file: " << adjacencyPath.string( ) << " was created" << std::endl;
    } catch ( const std::exception& e ) {
        std::cerr << "error: " << e.what( ) << std::endl;
        return 1;
    }
    return 0;
}
