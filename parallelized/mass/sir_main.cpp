/**
 * pagerank_main — PageRank-only benchmark binary.
 *
 * Compares per-iteration master coordination ("traditional") against the
 * compound Phase Pipeline (one runIterations round-trip). Walker agents
 * and BFS are deliberately out of scope; see graphwalk_main and bfs_main.
 *
 * Timing rule:
 *   sim time   = pure algorithm wall time (excludes MASS::init and graph load)
 *   total time = MASS::init -> finish, including graph load and result collect
 *
 * The harness consumes [METRIC] pagerank.* lines; the prose lines are kept
 * compatible with the older parse_graph.sh ("PageRank TRADITIONAL: ...").
 *
 * Usage:
 *   ./pagerank user pass machinefile port nProc nThr graphFile iterations [mode]
 *     mode: traditional | compound | both | verify (default both)
 */

#include "MASS.h"
#include "graph/GraphPlaces.h"
#include "graph/GraphTopology.h"
#include "graph/parsers/GraphParserFactory.h"
#include "IterationConfig.h"
#include "SIRVertex.h"
#include "Timer.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

#define PLACES_HANDLE 1

using namespace mass::graph;

static void usage(const char* p) {
  std::cerr << "Usage: " << p
            << " user pass machinefile port nProc nThr graphFile [options]"
            << "SIR options (all optional):\n"
            << "  --beta=<0..1>     base transmission probability per contact/day (default 0.05)\n"
            << "  --K=< >=0 >       prevalence reaction strength; 0 disables the scaling (default 10)\n"
            << "  --gamma=<0..1>    recovery probability per day (default 0.10)\n"
            << "  --prev=<0..1>     initial infection fraction (defualt 0.01)\n"
            << "  --seed=<uint64>   RNG seed (default 12345)\n"
            << "  --maxIter=< >=1 > maximum days to simulate (defualt 1000)\n"
}


static double betaEff(double beta, double K, int64_t numInfected, int64_t N) {
  
}


// Main function
int main(int argc, char* argv[]) {
  // Check arg count
  if (argc < 10) {
    usage(argv[0]);
    return 1;
  }

  // Retrieve 4 args needed for MASS initialization (USERNAME, PASSWORD, MACHINE_FILE, PORT)
  char* massArgs[4]     = {argv[1], argv[2], argv[3], argv[4]};
  
  // Retrieve the remaining required arguments 
  int nProc             = std::atoi(argv[5]);
  int nThreads          = std::atoi(argv[6]);
  std::string graphFile = argv[7];

  // Retrieve the optional args
  double beta     = (argc > 8)  ? std::stod(argv[8])    : 0.05;
  double K        = (argc > 9)  ? std::stod(argv[9])    : 10;
  double gamma    = (argc > 10) ? std::stod(argv[10])   : 0.10;
  double prev_0   = (argc > 11) ? std::stod(argv[11])   : 0.01;
  uint64_t seed   = (argc > 12) ? std::stoull(argv[12]) : 12345;
  int maxDays     = (argc > 13) ? std::stoi(argv[13])   : 1000;

  // Initialize MASS
  std::cout << "\n[LOG] MASS::init..." << std::endl;
  MASS::init(massArgs, nProc, nThreads);

  // Start the timer
  Timer total;  
  total.start();

  // Load the graph
  std::cout << "[LOG] Loading graph: " << graphFile << std::endl;
  GraphPlacesConfig cfg;
  cfg.handle = PLACES_HANDLE;
  cfg.className = "SIRVertex";
  cfg.argument = nullptr;
  cfg.argumentSize = 0;
  cfg.directed = false;
  cfg.indexOrder = GraphTopology::IndexOrder::BFS;  // Taken from pagerank_main.cpp
  cfg.partitionScheme = PartitionScheme::BLOCK;     // Taken from pagerank_main.cpp
  cfg.combinerOp = GraphCombinerOp::SUM_DOUBLE;     // Taken from pagerank_main.cpp

  // Create the graph using the configuration above
  GraphPlaces* gp = new GraphPlaces(cfg, graphFile, "edgelist");
  int totalVertices = gp->getGlobalVertexCount();
  std::cout << "[LOG] Graph loaded: " << totalVertices << " vertices" << std::endl;


  // Initialize the SIR vertices

  // TODO: callAll(SIRVertex::init, ...)


  // Count / log initial states for Day -1


  // Compute Prevalance, P and betaEff, so that Day0 has a valid P value 

  // TODO: int P = I / totalVertices


  // Start the simulation
  for (int day = 0; day < maxDays; day++) {

    // Create the StepArgs{betaEff, gamma, day} argument for the update step


    // Exchange neighbor states among vertices

    // TODO: exchangeNeighbors(SIRVertex::scatter)


    // Update vertex states
    
    // TODO: callAll(SIRVertex:update, ...)


    // Collect the counts

    // Log the day and state counts

    // Update P and betaEff for next round

  }

  // Clean up MASS
  std::cout << "\n[LOG] MASS::finish..." << std::endl;
  MASS::finish();
  return 0;
}
