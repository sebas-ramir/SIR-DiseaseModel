#ifndef SIR_VERTEX_H
#define SIR_VERTEX_H

#include "graph/GraphVertex.h"
#include "MethodRegistry.h"
#include <cstring>
#include <cstdint>

using namespace mass::graph;

// Argument used for UPDATE step
struct StepArgs { 
    double betaEff;     // Effective transmission probability rate for this day 
    int64_t day;        // Current day, feeds the RNG hash using splitmix64
};

// Arguments used for initializing vertex
struct InitArgs {
    double prev_0;      // Inital Prevelance value
    double gammaRate;   // The recovery rate
    uint64_t seed;      // Seed for RNG hash function
    uint64_t idOffset;  
};

// Define the possible states a Place can have
enum State : uint8_t { S = 0, I = 1, R = 2};

class SIRVertex : public GraphVertex {
public:

    SIRVertex(void* argument) : GraphVertex(argument) {}

    // Register the Place methods with MASS for remote invocation
    MASS_DISPATCH_TABLE(SIRVertex,
        MASS_METHOD(SIRVertex, init),
        MASS_METHOD(SIRVertex, scatter),
        MASS_METHOD(SIRVertex, update),
        MASS_METHOD(SIRVertex, collectState),
        MASS_METHOD(SIRVertex, print)
    )

    // Define the function signatures
    void* init(void* argument);
    void* scatter(void* argument);
    void* update(void* argument);           // argumnet is StepArgs*
    void* collectState(void* argument);     // returns int*
    void* print(void* argument);


private:
    int state_          = S;    // make it an int so that when results are collected they are sizeof(int)
    int sendState_      = S;    // storage used for outMessage each iteration (day) when scattered
    uint64_t seed_      = 0;    // set in init
    double gamma_       = 0.0;  // set in init
    uint64_t idOffset_  = 0;
};

#endif // SIR_VERTEX_H