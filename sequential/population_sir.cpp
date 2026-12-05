// Pseudocode for the sequential population-count SIR model
//
// PROCEDURE SIR_Sequential(N, I0, R0, beta, gamma, T, writer)
//   Require a positive integer population N and a nonnegative integer day limit T.
//   Require nonnegative integer I0 and R0 with I0 + R0 at most N.
//   Require finite, nonnegative daily rates beta and gamma.
//
//   Set (S, I, R) to (N - I0 - R0, I0, R0).
//   Send (0, S, I, R) to the trajectory writer.
//
//   FOR each day t from 0 through T - 1
//     IF I is zero, stop.
//
//     Using the counts at the start of day t, calculate in real arithmetic
//       expected_infections = beta × S × I / N
//       expected_removals   = gamma × I
//
//     Round each expectation to the nearest integer, with exact halves rounded up.
//     Clamp the rounded infections to [0, S] and the rounded removals to [0, I].
//     Call the resulting counts new_infections and new_removals.
//
//     Calculate all three next counts before changing any current count
//       next_S = S - new_infections
//       next_I = I + new_infections - new_removals
//       next_R = R + new_removals
//
//     Replace (S, I, R) with (next_S, next_I, next_R).
//     Check that each count is nonnegative and S + I + R equals N.
//     Send (t + 1, S, I, R) to the writer, including the day on which I reaches zero.
//   END FOR
// END PROCEDURE
