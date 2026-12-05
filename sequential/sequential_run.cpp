// Sequential run controller — pseudocode only
//
// Planned invocations from the repository root (arguments to the future runner)
//   graph
//     Default input: data/pokec/pokec.adj
//   graph --profiles data/pokec/soc-pokec-profiles.txt --relationships data/pokec/soc-pokec-relationships.txt
//   graph --profiles data/synthetic/5000_profiles.txt --relationships data/synthetic/5000_relationships.txt
//   graph --weighted data/synthetic/graph.txt
//   graph --adj data/pokec/pokec.adj --max-steps 0
//   population --N 100 --I0 1 --R0 0 --beta 0.15 --gamma 0.10 --max-steps 10
//
// PROCEDURE Run(request)
//   Select the requested model and validate its parameters before loading data.
//   Create a trajectory writer for standard output. Write diagnostics to standard error.
//   IF the request selects the population model
//     Pass the six numeric inputs and the writer to SIR_Sequential.
//   ELSE IF the request selects the graph model
//     Accept --beta, --gamma, --K, --init-prevalence, --seed, and --max-steps.
//     Use the defaults and bounds documented in Simulate_Graph.
//     Select exactly one graph input form. With no input options, use the default above.
//     Require both paths for paired input. Report conflicting or incomplete options.
//     Ask the selected graph reader to load an immutable contact graph.
//     Supply the graph, validated parameters, seeded draw provider, and writer to Simulate_Graph.
//   ELSE report an unknown model.
//   Report an input or output failure and end the run with a failure status.
// END PROCEDURE
//
// Trajectory writer contract
//   On the first record, emit the CSV header day,S,I,R. Emit one row per record,
//   including day zero and the terminal day. Report write or flush failures.
//   A test recorder may collect the same records in memory.
//
// Acceptance checks for the future runner
//   With max steps zero, Pokec produces exactly the day-zero row after the header.
//   S + I + R must equal 1,632,803. With initial prevalence zero, I and R are zero.
//   For identical parameters and seed, compare the entire raw-pair and prepared
//   Pokec trajectories day by day. Repeat a run to check reproducibility.
//   The generated 5,000-profile pair must give N = 5,000, including isolated users.
//   Reader fixture: profiles 10, 20, 30, 40 and pairs (20,10), (10,20),
//   (20,30), (30,30) must yield the chain 10–20–30 and isolated vertex 40.
//   With a test draw provider that initializes only ID 10 as infectious,
//   beta = gamma = 1 and K = 0, expect (S,I,R) by day to be (3,1,0),
//   (2,1,1), (1,1,2), (1,0,3). Repeat for each reader using equivalent data.
//   For the population example above, nearest-integer rounding keeps the first
//   day at (99, 1, 0). Its initialization requires only the population inputs.
