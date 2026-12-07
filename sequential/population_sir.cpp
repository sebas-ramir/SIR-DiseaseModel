#ifndef POPULATION_SIR_CPP
#define POPULATION_SIR_CPP

#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>

#include "trajectory_writer.h"

using namespace std;

/// Receives one trajectory record: (day, S, I, R).
using PopulationWriter = TrajectoryWriter;

/// Rounds a nonnegative expectation to the nearest integer (exact halves round up), then clamps it to [0, upperBound].
/// <returns>The rounded and clamped count.</returns>
static inline int64_t roundAndClamp(double expected, int64_t upperBound) {
    if (!(expected > 0.0)) {
        return 0;
    }
    if (expected >= static_cast<double>(upperBound)) {
        return upperBound;
    }
    // Compare the fraction with 0.5 directly; floor(x + 0.5) can round up values just below one half.
    const double whole = floor(expected);
    const double fraction = expected - whole;
    int64_t rounded = static_cast<int64_t>(whole);
    if (fraction >= 0.5) {
        ++rounded;
    }
    return rounded;
}


/// Runs the sequential aggregate SIR model for at most maxDays days and reports every day to the writer, starting with day 0.
/// Each day applies infections (beta * S * I / N) and removals (gamma * I) together from the start-of-day counts, and stops once 'I' reaches zero.
/// Throws invalid_argument for out-of-range parameters and logic_error if S + I + R stops equaling N.
inline void SIR_Sequential(int64_t n, int64_t initialInfectious, int64_t initialRemoved,
                           double beta, double gamma, int64_t maxDays,
                           const TrajectoryWriter& writer) {
    if (n <= 0) {
        throw invalid_argument("N must be a positive integer.");
    }
    if (maxDays < 0) {
        throw invalid_argument("T must be a nonnegative integer.");
    }
    if (initialInfectious < 0 || initialRemoved < 0 || initialInfectious > n - initialRemoved) {
        throw invalid_argument("I0 and R0 must be nonnegative with I0 + R0 <= N.");
    }
    if (!isfinite(beta) || beta < 0.0 || !isfinite(gamma) || gamma < 0.0) {
        throw invalid_argument("beta and gamma must be finite and nonnegative.");
    }

    int64_t s = n - initialInfectious - initialRemoved;
    int64_t i = initialInfectious;
    int64_t r = initialRemoved;
    writer(0, s, i, r);

    for (int64_t t = 0; t < maxDays; ++t) {
        if (i == 0) {
            break;
        }

        const double expectedInfections =
            beta * static_cast<double>(s) * static_cast<double>(i) / static_cast<double>(n);
        const double expectedRemovals = gamma * static_cast<double>(i);
        const int64_t newInfections = roundAndClamp(expectedInfections, s);
        const int64_t newRemovals = roundAndClamp(expectedRemovals, i);

        // Both counts were computed from the start-of-day values, so the updates can be applied in place.
        s -= newInfections;
        i += newInfections - newRemovals;
        r += newRemovals;

        // Defensive check required by the model; the clamping above should make it impossible to fail.
        if (s < 0 || i < 0 || r < 0 || s + i + r != n) {
            throw logic_error("Population invariant violated on day " + to_string(t + 1) + ".");
        }
        writer(t + 1, s, i, r);
    }
}

#endif  // POPULATION_SIR_CPP
