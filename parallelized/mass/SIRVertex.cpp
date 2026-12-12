#include "SIRVertex.h"
#include "MASS_base.h"
#include <sstream>
#include <vector>
#include <cstring>

static const int64_t INIT_DAY = -1;

/**
 * splitmix64 finalizer
 *
 * Taken from the public-domain SplitMix64 generator by Sebastiano Vigna,
 * available at https://prng.di.unimi.it/splitmix64.c.
 *
 * It has been used here as a stateless hash: instead of incrementing an 
 * internal state, it takes a 64-bit input and returns a well-mixed 64-bit 
 * output. The same input always gives the same output, so results do not 
 * depend on how many processes or threads used. Helpful for checking correctness
 * of the algorithm across distributed frameworks and environments and implementing
 * deterministic behavior.
 *
 * @param   z           Some 64-bit input, in our case either a day number or vertex ID
 * @return              uint64_t, a hash output
 */
static uint64_t splitmix64(uint64_t z) {
    // Add the golden ratio to input z
    z += 0x9E3779B97F4A7C15ULL;

    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}


/**
 * Computes a random probability between 0 and 1 (inclusive)
 * from the given vertexId and day.
 * @param seed          Seed for RNG seeding
 * @param vId           Id of the vertex
 * @param day           The current day of the simulation
 *
 * @return              double, probability in [0, 1)
 */
static double randomUnit(uint64_t seed, uint64_t vId, int64_t day) {
    uint64_t h = splitmix64(seed ^ vId);
    h = splitmix64(h ^ (uint64_t)day);
    // Convert 64-bit hash back to a number between 0 and 1 (probability)
    return (double)(h >> 11) * (1.0 / 9007199254740992.0);
}


/**
 * Calculates the probability threshold of a vertex becoming infectious.
 * Rather than test if any one neighbor infects the vertex, it would be 
 * easier to figure out the probability all neighbors fail, and then subtract
 * that probability from 1, resulting in the probability at least one succeeds.
 *
 * @param betaEff        Effective transmission rate for the day
 * @param numInfected    The number of infected neighbors
 *
 * @return              double, probability threshold of the vertex becoming infected
 */
static double infectionProb(double betaEff, int numInfected) {
    const double q = 1.0 - betaEff;     // Chance for a single neighbor to fail infecting the vertex
    double power = 1.0;
    // Multiply that chance of failure for each infected neighbor
    for (int i = 0; i < numInfected; ++i) power *= q;
    // Return 1 - chance that all neighbors fail, this is equivalent to at least one succeeding
    return 1.0 - power;
}


/**
 * Compute next State of the vertex. Compute a random unit u, compare it against:
 *  - The probability of infection, prob_infect, if State is S
 *  - The recovery rate, GAMMA, if State is I
 *
 * Return the next State in the sequence if u is lower than the compared value.
 * If the current State is R, return early with State R.
 *
 * @param cur           Current vertex State (S, I, or R)     
 * @param numInfected   The number of infected neighbors the vertex has
 * @param betaEff       Effective transmission rate for the day (calcualted from Prevalance and K)
 * @param gamma         Recovery rate
 * @param seed          Seed for RNG seeding
 * @param vId           Id of the vertex
 * @param day           The current day of the simulation
 * 
 * @return              State, the new vertex State (S, I, or R)
 */
static State nextState(State cur, int numInfected, double betaEff, double gamma, 
                        uint64_t seed, uint64_t vId, int64_t day) {
    // If the current State is R, don't bother computing anything
    if (cur == R) return R;
    
    // Compute a random unit [0, 1) from the day and  vertex ID
    double u = randomUnit(seed, vId, day);
    // If the current State is 'S', suceptible, test for infection
    if (cur == S) return (u < infectionProb(betaEff, numInfected)) ? I : S;    // If the current State is 'I', Infected, test for recovery
    if (cur == I) return (u < gamma) ? R : I;

    // Handle edge case that the vertex does not have a State for some reason
    return R;
}


// Export instantiate() and destroy() functions so MASS can load the SIRVertex class
extern "C" Place* instantiate(void* argument) { return new SIRVertex(argument); }
extern "C" void destroy(Place* object) { delete object; }


// ###########################################################
// SIRVertex class functions 
// ###########################################################


/**
 * Initial the State of the vertex. Generates a random unit with
 * randomUnit, compares against the initial prevalence of the infection, INIT_PREV.
 * @param argument      InitArg; holds the seed for randomUnit() RNG and initial prevalence
 * 
 * @return              nullptr (nothing to return)
 */
void* SIRVertex::init(void* argument) {
    InitArgs* a = (InitArgs*)argument;

    seed_       = a->seed;          // Needed for update
    gamma_      = a->gammaRate;     // Needed for update
    idOffset_   = a->idOffset;

    state_ = (randomUnit(seed_, getGlobalIndex() + idOffset_, INIT_DAY) < a->prev_0) ? I : S;
    return nullptr;
}


/**
 * Prepate outMessage and outMessage_size for exchangeAll() communication.
 * outMessage points at what is passed to it, so we make sendState_ so that 
 * we can provided stable storage. state_ does not work, it is subject to change
 * so it is not reliable, this mimics the use of contribution_ in the PageRankVertex
 * implementation.
 *
 * @param argument      Not used
 * 
 * @return              nullptr (nothing to return)
 */
void* SIRVertex::scatter(void* argument) {
    // If infected, setup the outMessage for exchangeNeighbors
    if (state_ == I) {
        sendState_ = I;
        outMessage = &sendState_;
        outMessage_size = sizeof(int);
    } else {
        // Otherwise, keep it blank, so it gets skipped.
        outMessage = nullptr;
        outMessage_size = 0;
    }

    return nullptr;
}


/**
 * Updates the vertex's State from S -> I or I -> R.
 * @param argument      StepArgs; holds current day number and betaEff for the day
 * 
 * @return              nullptr (nothing to return)
 */
void* SIRVertex::update(void* argument) {
    StepArgs* a = (StepArgs*)argument;   // Convert the argument to StepArgs
    
    int numInfected = 0;     // Number of infectious neighbors
    // Iterate through all received messages from neighbors, I -> numInfected++
    for (size_t i = 0; i < inMessages.size(); i++) {
        if (inMessages[i] != nullptr && *(int*)inMessages[i] == I) numInfected++;
    }

    // Update the State
    state_ = nextState((State)state_, numInfected, a->betaEff, gamma_, 
                        seed_, getGlobalIndex() + idOffset_, a->day);

    return nullptr;
}


/**
 * Return the State of the vertex.
 * @param argument      Not used
 *
 * @return              State, current vertex State (S, I, or R)
 */
void* SIRVertex::collectState(void* argument) {
    return &state_;
}


/**
 * Prints the state of the vertex
 * @param argument      Not used
 * 
 * @return              nullptr (nothing to return)
 */
void* SIRVertex::print(void* argument) {
    // Use MASS_base::log() instead of cout/cerr, if place is on remote machine it will not appear in master machine logs.
    std::ostringstream msg;
    msg.str("");     // 'Flush' any old contents
    msg << "place[" << getGlobalIndex() << "] state = " << state_;
    MASS_base::log( msg.str() );

    return nullptr;
}