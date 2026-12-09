#ifndef SIR_GRAPH_MODEL_H
#define SIR_GRAPH_MODEL_H

#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

enum class VertexState : uint8_t { Susceptible, Infectious, Removed };
inline constexpr int64_t initialGraphDay = -1;

struct GraphParameters {
    double beta = 0.05;      // Baseline daily probability of transmission from one infectious neighbor.
    double K = 10.0;         // Scales the response to current prevalence in beta / (1 + K * prevalence).
    double gamma = 0.10;     // Daily probability that an infectious vertex recovers and enters the removed state.
    double prev = 0.01;      // Probability that each vertex starts the simulation infectious.
    uint64_t seed = 12345;   // Seed for reproducible random draws keyed by vertex ID and simulation day.
    int64_t maxIter = 1000;  // Maximum daily updates. The simulation stops early when no infectious vertices remain.
};

inline bool isProbability(double value) {
    return value >= 0.0 && value <= 1.0;
}

inline void validateGraphParameters(const GraphParameters& parameters) {
    if (!isProbability(parameters.beta) || !isProbability(parameters.gamma) || !isProbability(parameters.prev)) {
        throw std::invalid_argument("beta, gamma and prev must be finite and in [0, 1].");
    }
    if (!std::isfinite(parameters.K) || parameters.K < 0.0) {
        throw std::invalid_argument("K must be finite and nonnegative.");
    }
    if (parameters.maxIter < 1) {
        throw std::invalid_argument("maxIter must be at least 1.");
    }
}

struct StateCounts {
    int64_t s = 0;
    int64_t i = 0;
    int64_t r = 0;

    void add(VertexState state) {
        switch (state) {
            case VertexState::Susceptible: ++s; break;
            case VertexState::Infectious: ++i; break;
            case VertexState::Removed: ++r; break;
        }
    }
};

inline double effectiveBeta(double beta, double K, uint64_t infectious, uint64_t population) {
    const double prevalence = static_cast<double>(infectious) / static_cast<double>(population);
    return beta / (1.0 + K * prevalence);
}

// Each worker can cache probabilities up to the largest exposure count it has seen.
// Retain the survival power between entries so every worker multiplies in the same order.
class InfectionTable {
public:
    void setBeta(double betaEff) {
        const double q = 1.0 - betaEff;
        if (q != q_) {
            q_ = q;
            power_ = 1.0;
            probabilities_.resize(1);
        }
    }

    double probability(uint64_t exposures) {
        while (probabilities_.size() <= exposures) {
            power_ *= q_;
            probabilities_.push_back(1.0 - power_);
        }
        return probabilities_[exposures];
    }

private:
    double q_ = 1.0;
    double power_ = 1.0;
    std::vector<double> probabilities_{0.0};
};

template <typename DrawProvider>
VertexState initialVertexState(uint64_t id, double prev, const DrawProvider& draw) {
    return draw.randomUnit(id, initialGraphDay) < prev ? VertexState::Infectious : VertexState::Susceptible;
}

template <typename DrawProvider>
VertexState advanceVertex(VertexState state, uint64_t exposures, uint64_t id, int64_t day,
                          double gamma, InfectionTable& table, const DrawProvider& draw) {
    if (state == VertexState::Susceptible && draw.randomUnit(id, day) < table.probability(exposures)) {
        return VertexState::Infectious;
    }
    if (state == VertexState::Infectious && draw.randomUnit(id, day) < gamma) {
        return VertexState::Removed;
    }
    return state;
}

#endif  // SIR_GRAPH_MODEL_H
