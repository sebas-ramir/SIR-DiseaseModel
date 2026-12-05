// Graph reader contracts and graph construction — pseudocode only
//
// Each reader returns the same read-only ContactGraph with a vertex count,
// maximum degree, original ID per vertex, and a neighbor range of dense indices.
// Keep one vertex per declared ID, including isolates. Each undirected contact
// appears once in each endpoint's range. All readers accept noncontiguous IDs.
//
// PROCEDURE Read_Profile_And_Relationship_Files(profiles, relationships)
//   Stream profile rows. Read the unsigned ID before the first tab; discard
//   the remaining fields. Real Pokec has 60 fields and the generator writes 8.
//   Declare every profile ID as a vertex. Reject duplicate or malformed IDs.
//   Stream each relationship row as two tab-separated unsigned IDs.
//   Require both endpoints to exist in the profile IDs. Retain one contact
//   even when a relationship occurs in only one direction.
//   Send each pair to the undirected graph builder below and return its graph.
// END PROCEDURE
//
// PROCEDURE Read_Weighted_Adjacency(graph.txt)
//   Read each row as source=neighbor,weight;neighbor,weight;...
//   Declare the source even if the right side is empty. Vertex zero is valid.
//   Parse neighbor IDs and distances; use the endpoint IDs to build contacts.
//   Verify unique source rows and that every neighbor has a source row by end of file.
//   Return the graph from the same undirected graph builder.
// END PROCEDURE
//
// PROCEDURE Build_Undirected_Graph(vertices, contact pairs)
//   Skip self-loops. Stream each remaining pair as (smaller ID, larger ID)
//   into bounded-size sorted runs on temporary storage. Merge the runs and
//   discard repeated pairs, including pairs produced by reciprocal relationships.
//   Assign dense indices in numeric original-ID order. Keep the reverse mapping.
//   Count degrees from unique pairs using 64-bit totals. Prefix-sum the degrees
//   into N + 1 offsets. Replay the unique pairs and fill both endpoints' slices
//   in a contiguous neighbor array. Zero-degree vertices receive empty slices.
//   Sort each slice by index and expose the completed graph for read-only use.
//   Release temporary storage on success or failure.
// END PROCEDURE
//
// PROCEDURE Read_Prepared_Adjacency(pokec.adj)
//   First pass: each whitespace-separated row starts with the original vertex ID
//   followed by its neighbors. A single ID declares an isolate. Read in numeric
//   row order, check IDs are strictly increasing, record degrees and compute offsets.
//   Second pass: translate neighbors to dense indices and fill the slices directly.
//   Require known endpoints, strictly increasing neighbors, and no self-loops.
//   Check each contact has its reverse using the sorted neighbor slices.
//   Return the same ContactGraph. The simulation can now use the same operations
//   for all three sources without inspecting filenames or storage details.
// END PROCEDURE
//
// For every reader, reject an empty population. Report file and row for malformed
// input. Complete graph validation before sending day zero to the writer.
