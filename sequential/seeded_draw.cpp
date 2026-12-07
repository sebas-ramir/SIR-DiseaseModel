#ifndef SEEDED_DRAW_CPP
#define SEEDED_DRAW_CPP

#include <cstdint>

/// Applies one stateless SplitMix64 round to a single word.
/// <returns>The mixed 64-bit word.</returns>
static inline uint64_t splitmix64(uint64_t word) {
    word += 0x9E3779B97F4A7C15ULL;
    word = (word ^ (word >> 30)) * 0xBF58476D1CE4E5B9ULL;
    word = (word ^ (word >> 27)) * 0x94D049BB133111EBULL;
    return word ^ (word >> 31);
}


/// Provides reproducible uniform draws keyed on (seed, vertex ID, day).
class SeededDraw {
public:
    /// Initializes a new instance of the SeededDraw class.
    
    explicit SeededDraw(uint64_t seed) : seed_(seed) {}

    
    /// Computes the upper 53 bits of the hash for a vertex and day, before conversion to binary64.
    /// <returns>An integer in [0, 2^53).</returns>
    uint64_t Bits53(uint64_t vertexId, int64_t day) const {
        uint64_t h = splitmix64(seed_ ^ vertexId);
        h = splitmix64(h ^ static_cast<uint64_t>(day));
        return h >> 11;
    }

    
    /// Computes a uniform draw in [0, 1) for a vertex and day.
    /// <returns>The value <c>Bits53(vertexId, day) * 2^-53</c> as a binary64.</returns>
    double randomUnit(uint64_t vertexId, int64_t day) const {
        return static_cast<double>(Bits53(vertexId, day)) * (1.0 / 9007199254740992.0);  // 2^-53
    }


private:
    /// The unsigned 64-bit seed bound for the whole run.
    uint64_t seed_;
};

#endif  // SEEDED_DRAW_CPP
