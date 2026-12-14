// Given a text file FILENAME storing graph matrix data,
// output a file with the same data in adjacency list

// The input file must have lines with 2 ints each

#include <cassert>
#include <fstream>
#include <iostream>
#include <list>
#include <string>
#include <sstream>

using namespace std;

void convertToList(const string& inputFile, const string& outputFile, const bool includeDegree);

int main(const int argc, char* argv[]) {
    // Read parameters and ensure correctness
    if (argc < 3 || argc > 4) {
        cout << "usage: graphconvert inputfile outputfile [-d]" << endl;
        return 0;
    }

    const string inputFile = argv[1];
    const string outputFile = argv[2];

    // Whether to include each node's degree on the line after the tab
    bool includeDegree = false;
    if (argc == 4) {
        const string arg = argv[3];
        includeDegree = arg == "-d";
    }

    // Process all the data
    convertToList(inputFile, outputFile, includeDegree);
}

// Print one line to the file
void printLine(ofstream& outFile, const int currentNodeID, const list<int>& neighbors, const bool includeDegree) {
    outFile << currentNodeID << "\t";
    if (includeDegree) {
        outFile << neighbors.size() << " ";
    }
    for (const int neighbor : neighbors) {
        outFile << neighbor << " ";
    }
    outFile << "\n";
}

// Read the input file and write it in list format to the output file
void convertToList(const string& inputFile, const string& outputFile, const bool includeDegree) {
    // Open the input file
    ifstream fileStream(inputFile);
    if (!fileStream.is_open())
    {
        cerr << "Could not open file: " << inputFile << endl;
        return;
    }

    // Open the output file
    ofstream outFile(outputFile, std::ios::out);

    cout << "Converting data from " << inputFile << endl;

    // Read each line
    int currentNodeID = -1;
    list<int> neighbors;
    string inputLine;
    while (getline(fileStream, inputLine) && !inputLine.empty())
    {
        // Ignore lines starting with # (comments)
        if (inputLine[0] == '#') {
            continue;
        }

        // Split the string into start node and end node of the edge
        istringstream lineStream(inputLine);
        int startNode;
        int endNode;
        lineStream >> startNode;
        lineStream >> endNode;

        // Edge case: if the first node in the file, set current node ID
        if (currentNodeID == -1) {
            currentNodeID = startNode;
        }

        // If there is a new starting node, write the previous node's data to the file
        if (startNode != currentNodeID) {
            printLine(outFile, currentNodeID, neighbors, includeDegree);

            // Clear the data of previous node
            currentNodeID = startNode;
            neighbors.clear();
        }

        // Add the end node to the neighbor list
        neighbors.push_back(endNode);
    }

    // Write the last line here to solve the fence post error
    printLine(outFile, currentNodeID, neighbors, includeDegree);
    outFile.close();
}
