/**
 * sir_main — SIR benchmark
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
#include <fstream>

#define PLACES_HANDLE 1

using namespace mass::graph;

// Store the counts of each state in the population
struct Counts{
  int64_t s_count = 0;
  int64_t i_count = 0;
  int64_t r_count = 0;
};


// ###########################################################
// Helper functions 
// ###########################################################


static void usage(const char* p) {
  std::cerr << "Usage: " << p
            << " user pass machinefile port nProc nThr graphFile [options]\n"
            << "SIR options (all optional):\n"
            << "  --beta=<0..1>     base transmission probability per contact/day (default 0.05)\n"
            << "  --K=< >=0 >       prevalence reaction strength; 0 disables the scaling (default 10)\n"
            << "  --gamma=<0..1>    recovery probability per day (default 0.10)\n"
            << "  --prev=<0..1>     initial infection fraction (default 0.01)\n"
            << "  --seed=<uint64>   RNG seed (default 12345)\n"
            << "  --maxIter=< >=1 > maximum days to simulate (default 1000)\n";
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
  return beta / (1.0 + K * ((double)numInfected / (double)N));
}


/**
 * Counts the number of S, I, and R vertices in the graph. Returns an instance
 * of the Counts struct that holds all three counts per day.
 *
 * @param gp              Pointer to the GraphPlaces object
 * @param N               Total number of vetices in the graph
 *
 * @return                Counts, holds all three counts for the day.
 */
static Counts collectCounts(GraphPlaces* gp, int64_t N) {
  Counts c;

  // Collect states from the population
  int* states = (int*)gp->callAll("SIRVertex::collectState", (void**)nullptr, 0, sizeof(int));

  // Count the states
  for (int64_t v = 0; v < N; v++) {
    if      (states[v] == S)  c.s_count++;
    else if (states[v] == I)  c.i_count++;
    else                      c.r_count++;
  }
  return c;
}


/**
 * Opens an output file stream to a CSV file for logging day states.
 *
 * @param out           The outptu file steram
 * @param path          Path to the csv file
 */
static void openCsv(std::ofstream& out, const std::string& path) {
    out.open(path);
    if (!out) {
        std::cerr << "Cannot open output file: " << path << "\n";
        return;
    }
    out << "day,S,I,R\n";
}


/**
 * Logs the daily state counts in the file the ofstream outputs to.
 * 
 * @param out         The out put file stream
 * @param day         The current day number
 * @param c           The state counts, stored in a Counts struct
 */
static void logCounts(std::ofstream& out, int day, const Counts& c) {
    out << day << ',' << c.s_count << ',' << c.i_count << ',' << c.r_count << '\n';
    out.flush();
    
    // std::cout << "day " << day << "  S=" << c.s_count << "  I=" << c.i_count
    //           << "  R=" << c.r_count << std::endl;
}

// ###########################################################
// Main logic 
// ###########################################################

// Main function
int main(int argc, char* argv[]) {
  // Check arg count
  if (argc < 8) {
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
  std::string outFile   = "sir_results.csv";

  // Read the optional arguments, notify the user if there is at least one bad argument
  try {
    if (argc > 8)  beta       = std::stod(argv[8]);
    if (argc > 9)  K          = std::stod(argv[9]);
    if (argc > 10) gammaRate  = std::stod(argv[10]);
    if (argc > 11) prev_0     = std::stod(argv[11]);
    if (argc > 12) seed       = std::stoull(argv[12]);
    if (argc > 13) maxDays    = std::stoi(argv[13]);
    if (argc > 14) outFile    = argv[14];
  } catch (const std::exception& e) {
    std::cerr << "Bad Argument(s): " << e.what() << '\n';
    usage(argv[0]);
    return 1;
  }

  // Initialize MASS
  std::cout << "\n[LOG] MASS::init..." << std::endl;
  MASS::init(massArgs, nProc, nThreads);

  // Load the graph
  std::cout << "[LOG] Start the timer! Loading graph: " << graphFile << std::endl;

  // Start the timer
  Timer load_timer;  
  load_timer.start();

  GraphPlacesConfig cfg;
  cfg.handle = PLACES_HANDLE;
  cfg.className = "SIRVertex";
  cfg.argument = nullptr;
  cfg.argumentSize = 0;
  cfg.directed = false;
  cfg.indexOrder = GraphTopology::IndexOrder::LEXICOGRAPHIC;
  cfg.partitionScheme = PartitionScheme::BLOCK;     // Taken from pagerank_main.cpp
  cfg.combinerOp = GraphCombinerOp::NONE;

  // Create the graph using the configuration above
  GraphPlaces* gp = new GraphPlaces(cfg, graphFile, "edgelist");
  int64_t totalVertices = gp->getGlobalVertexCount();
  std::cout << "[LOG] Graph loaded: " << totalVertices << " vertices" << std::endl;

  // Initialize the SIR vertices
  InitArgs iArgs{prev_0, gammaRate, seed, 1};   // Pass a 1 for offset, Pokec is 1-based indexing
  gp->callAll("SIRVertex::init", &iArgs, sizeof(iArgs));

  // Stop the load timer
  load_timer.stop();

  // DEBUG: cPrint out vertex IDs:
  // gp->callAll("SIRVertex::print", (void**)nullptr, 0);

  // Start the execution timer
  std::cout << "[LOG] Start the timer! Beginning Execution" << std::endl;
  Timer execution_timer;
  execution_timer.start();

  // Open an output file for recording the state of each day
  std::ofstream csv;
  openCsv(csv, outFile);
  if (!csv) { MASS::finish(); return 1; }
  Counts c = collectCounts(gp, totalVertices);
  logCounts(csv, -1, c);

  // Compute betaEff, so that Day0 has a valid betaEff value (removes the need for edge case code)
  double be = betaEff(beta, K, c.i_count, totalVertices);

  // Start the simulation
  for (int day = 0; day < maxDays; day++) {

    // Create the StepArgs for update step
    StepArgs sArgs{be, day};

    // Exchange neighbor states among vertices
    gp->exchangeNeighbors("SIRVertex::scatter");

    // Update vertex states
    gp->callAll("SIRVertex::update", &sArgs, sizeof(sArgs));

    // Collect the counts
    c = collectCounts(gp, totalVertices);

    // Log the day and state counts
    logCounts(csv, day, c);

    // Update betaEff for next round
    be = betaEff(beta, K, c.i_count, totalVertices);

    // Break the loop if no infectious vertices remain.
    if (c.i_count <= 0) break;

  }

  // Record execution time
  execution_timer.stop();
  std::cout << "\n--- RESULTS ---" << std::endl;
  std::cout << "[METRIC] Loading time: " << std::fixed << std::setprecision(2)
            << load_timer.getElapsedMs() << " ms"
            << "  (excludes MASS::init)" << std::endl;
  std::cout << "[METRIC] Execution time: " << std::fixed << std::setprecision(2)
            << execution_timer.getElapsedMs() << " ms";

  // Clean up MASS
  std::cout << "\n[LOG] MASS::finish..." << std::endl;
  MASS::finish();
  return 0;
}