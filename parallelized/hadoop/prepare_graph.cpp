/// Prepares the static graph once, before initialization, and writes it to standard output.
/// Usage:  prepare_graph --adj FILE
///         prepare_graph --weighted FILE
///         prepare_graph --profiles FILE --relationships FILE
/// Output is one whitespace-separated row "vertexId neighborId ..." per vertex, in original ID order.
/// All IDs are the original unsigned IDs. A row containing just an ID declares an isolate.
/// A prepared adjacency file is validated by the sequential reader and rewritten in the same form.
///
/// The readers keep every declared vertex, check endpoints, skip self-loops, and merge duplicate
/// and reciprocal edges into one undirected contact, so every implementation sees the same graph.
/// Weighted input supplies neighbor IDs; the SIR model counts each contact once.

#include <iostream>
#include <string>
#include <vector>

#include "../../sequential/graph_input.cpp"

using namespace std;

/// Reads the graph selected by the command line. Throws invalid_argument for any other form of arguments.
static ContactGraph loadGraph(const vector<string>& args) {
    if (args.size() == 3 && args[1] == "--adj") {
        return Read_Prepared_Adjacency(args[2]);
    }
    if (args.size() == 3 && args[1] == "--weighted") {
        return Read_Weighted_Adjacency(args[2]);
    }
    if (args.size() == 5 && args[1] == "--profiles" && args[3] == "--relationships") {
        return Read_Profile_And_Relationship_Files(args[2], args[4]);
    }
    throw invalid_argument("usage: prepare_graph --adj FILE | --weighted FILE | --profiles FILE --relationships FILE");
}

int main(int argc, char** argv) {
    try {
        const ContactGraph graph = loadGraph(vector<string>(argv, argv + argc));
        cerr << "Loaded " << graph.vertexCount << " vertices, " << graph.neighbors.size() / 2 << " contacts.\n";
        Write_Prepared_Adjacency(graph, cout);
    } catch (const exception& e) {
        cerr << "error: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
