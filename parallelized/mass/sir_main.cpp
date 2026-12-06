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

// ###########################################################
// Helper functions 
// ###########################################################


static void usage(const char* p) {
  std::cerr << "Usage: " << p
            << " user pass machinefile port nProc nThr graphFile [options]"
            << "SIR options (all optional):\n"
            << "  --beta=<0..1>     base transmission probability per contact/day (default 0.05)\n"
            << "  --K=< >=0 >       prevalence reaction strength; 0 disables the scaling (default 10)\n"
            << "  --gamma=<0..1>    recovery probability per day (default 0.10)\n"
            << "  --prev=<0..1>     initial infection fraction (default 0.01)\n"
            << "  --seed=<uint64>   RNG seed (default 12345)\n"
            << "  --maxIter=< >=1 > maximum days to simulate (default 1000)\n"
}


/**
 * Calculate the effective transmission rate, betaEff, for the given population state
 * @param beta            base transmission rate per contact/day
 * @param K               prevalence reaction strength
 * @param numInfected     number of infected vertices
 * @param N               total number of vertices
 * 
 * @return                double, the effective transmission rate
 */
static double betaEff(double beta, double K, int64_t numInfected, int64_t N) {
  return beta / (1.0 + K * ((double)numInfected / (double)N))
}


// ###########################################################
// Main logic 
// ###########################################################


// Main function
int main(int argc, char* argv[]) {
  // Check arg count
  if (argc < 10) {
    usage(argv[0]);
    return 1;
  }

  // Retrieve 4 args required for MASS initialization (USERNAME, PASSWORD, MACHINE_FILE, PORT)
  char* massArgs[4]     = {argv[1], argv[2], argv[3], argv[4]};
  
  // Retrieve the remaining required arguments 
  int nProc             = std::atoi(argv[5]);
  int nThreads          = std::atoi(argv[6]);
  std::string graphFile = argv[7];

  // Retrieve optional args, in this order: beta K gamma prev seed maxDays
  double beta           = 0.05;
  double K              = 10;
  double gammaRate      = 0.10;
  double prev_0         = 0.01;
  uint64_t seed         = 12345;
  int maxDays           = 1000;

  // Read the optional arguments, notify the user if there is at least one bad argument
  try {
    if (argc > 8)  beta       = std::stod(argv[8]);
    if (argc > 9)  K          = std::stod(argv[9]);
    if (argc > 10) gammaRate  = std::stod(argv[10]);
    if (argc > 11) prev_0     = std::stod(argv[11]);
    if (argc > 12) seed       = std::stoull(argv[12]);
    if (argc > 13) maxDays    = std::stoi(argv[13]);
  } catch (const std::exception& e) {
    std::cerr << "Bad Argument(s): " << e.what() << '\n';
    usage(argv[0]);
    return 1;
  }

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
  int64_t totalVertices = gp->getGlobalVertexCount();
  std::cout << "[LOG] Graph loaded: " << totalVertices << " vertices" << std::endl;

  // Initialize the SIR vertices

  InitArgs iArgs{prev_0, gammaRate, seed};
  gp->callAll("SIRVertex::init", &iArgs, sizeof(iArgs));
  
  // Count initial states for Day -1
  int64_t s_count = 0;
  int64_t i_count = 0;
  int64_t r_count = 0;

  int* states = (int*)gp->callAll("SIRVertex::collectState", (void**)nullptr, 0, sizeof(int));

  for (size_t v = 0; v < totalVertices; v++) {
    if      (states[v] == S) s_count++;
    else if (states[v] == I) i_count++;
    else    (states[v] == R) r_count++;
  }

  // Compute betaEff, so that Day0 has a valid betaEff value (removes the need for edge case code)
  double betaEff = betaEff(beta, K, i_count, totalVertices);

  // Start the simulation
  for (int day = 0; day < maxDays; day++) {

    // Create the StepArgs for update step
    StepArgs sArgs{betaEff, day};

    // Exchange neighbor states among vertices

    // TODO: Review documentation, can't find exchangeNeighbor, research exchangeAll usage.
    // TODO: exchangeNeighbors(SIRVertex::scatter)

    // Update vertex states

    gp->callAll("SIRVertex::update", &sArgs, sizeof(sArgs));

    // Collect the counts

    // Log the day and state counts

    // Update betaEff for next round
    
    
  }

  // Clean up MASS
  std::cout << "\n[LOG] MASS::finish..." << std::endl;
  MASS::finish();
  return 0;
}
