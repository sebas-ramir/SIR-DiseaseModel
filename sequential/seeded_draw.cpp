// Seeded draw provider — pseudocode only
//
// Bind the run's unsigned seed once. For each (original vertex ID, step), return
// Uniform01(seed, vertexID, step). Repeated requests must give the same result
// regardless of vertex traversal order or the order of earlier requests.
//
// Proposed shared random draw for reproducibility across frameworks
//
// FUNCTION Uniform01(seed, vertexID, step)
//   Use unsigned 64-bit words and logical right shifts throughout the hash.
//   Encode step -1 as the all-ones word. Keep original numeric vertex IDs.
//   Set h = Mix64(seed).
//   Set h = Mix64(h XOR vertexID).
//   Set h = Mix64(h XOR the unsigned 64-bit encoding of step).
//   Take the upper 53 bits of h and divide by 2^53 in binary64 to return u in [0, 1).
// END FUNCTION
//
// FUNCTION Mix64(word)
//   Apply the SplitMix64 mixing sequence. Additions and products wrap modulo 2^64.
//   Add 0x9E3779B97F4A7C15 to word.
//   Replace word with (word XOR (word shifted right by 30)) × 0xBF58476D1CE4E5B9.
//   Replace word with (word XOR (word shifted right by 27)) × 0x94D049BB133111EB.
//   Return word XOR (word shifted right by 31).
// END FUNCTION
