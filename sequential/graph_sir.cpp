// Pseudocode for the sequential graph-based SIR reference
//
// PROCEDURE Simulate_Graph(contactGraph, parameters, drawProvider, writer)
//   Defaults are beta = 0.15, gamma = 0.10, K = 20, initPrevalence = 0.01,
//   seed = 12345, and MAX_STEPS = 1000.
//   Require beta, gamma, and initPrevalence in [0, 1], finite K >= 0,
//   an unsigned 64-bit seed, and a nonnegative integer step limit.
//
//   Obtain N and the largest neighbor count from the read-only contactGraph.
//   Use the supplied parameters and the draw provider bound to their seed.
//   Allocate separate current and next state arrays with one entry per vertex.
//
//   FOR each vertex v
//     Ask the draw provider for u at (original ID of v, -1).
//     Set current[v] to infectious if u < initPrevalence, otherwise susceptible.
//   END FOR
//   Count (S, I, R) from current, set step to 0, and send (step, S, I, R) to the writer.
//
//   WHILE I > 0 and step < MAX_STEPS
//     Compute prevalence = I / N in binary64 arithmetic.
//     Compute betaEff = beta / (1 + K × prevalence) once for the whole graph.
//
//     Build the infection probability table once for this step, using binary64.
//       Set q = 1 - betaEff and power = 1.
//       FOR k from 0 through the largest neighbor count
//         Set pInfect[k] = 1 - power.
//         Set power = power × q.
//       END FOR
//
//     FOR each vertex v
//       Start next[v] at current[v].
//       IF current[v] is susceptible
//         Count its contactGraph neighbors whose current state is infectious. Call the count k.
//         IF the provider's draw for (original ID of v, step) is below pInfect[k]
//           Set next[v] to infectious.
//       ELSE IF current[v] is infectious
//         IF the provider's draw for (original ID of v, step) is below gamma
//           Set next[v] to removed.
//       A removed vertex keeps its removed state.
//     END FOR
//
//     Swap the current and next arrays after every vertex has been evaluated.
//     Count (S, I, R) from the new current array and check that S + I + R equals N.
//     Increment step and send (step, S, I, R) to the writer.
//   END WHILE
// END PROCEDURE
