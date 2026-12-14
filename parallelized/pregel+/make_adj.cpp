// Converts a profiles + relationships graph into the adjacency format pregel_app_sir.h reads:
//   id neighbor1 neighbor2 ...
// It uses the sequential reader, so both versions run on the same graph: every contact is listed
// in both directions, duplicates are merged and self-loops are dropped.
//
// Build: g++ -std=c++17 -O2 make_adj.cpp -o ../../build/make_adj
// Run:   ../../build/make_adj PROFILES RELATIONSHIPS OUTPUT

#include <exception>
#include <fstream>
#include <iostream>

#include "../../sequential/graph_input.cpp"

int main(int argc, char* argv[]) {
    if (argc != 4) {
        cerr << "usage: make_adj PROFILES RELATIONSHIPS OUTPUT\n";
        return 1;
    }
    try {
        const ContactGraph graph = Read_Profile_And_Relationship_Files(argv[1], argv[2]);
        ofstream out(argv[3], ios::binary);  // binary keeps LF line endings on every platform
        if (!out) {
            throw runtime_error(string("Cannot open ") + argv[3] + " for writing.");
        }
        Write_Prepared_Adjacency(graph, out);
        cout << "vertices=" << graph.vertexCount
             << " undirected_contacts=" << graph.neighbors.size() / 2 << '\n';
    } catch (const exception& e) {
        cerr << "error: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
