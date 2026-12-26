# Implementation

## Public C++ interface

Use `graft/graph.hpp` for graphs and graph IO, `graft/separator_tree.hpp` for
the separator tree, and `graft/index_data.hpp` for topology metadata. Use
`graft/maintenance.hpp` for update batches, `graft/query.hpp` for query pairs,
and `graft/input.hpp` for workload parsers. Link `graft_cpu`.
`graft/reference.hpp` exposes a dense CPU oracle that rebuilds after updates.
Use `graft::CpuIndex` for a core index and `graft::PrunedCpuIndex` for
original vertex IDs and peeled forests. The parallel GRAFT-CPU described in
the paper lives in the experiment sources.

Include `graft/gpu.hpp` and link `graft_gpu` to maintain labels on CUDA. See [the compiled example](../examples/demo.cpp) for construction, updates, and both query methods. Metadata must outlive the index. CUDA calls complete synchronously. The caller serializes access to a shared index, keeps CUDA device 0 active in the process-visible device list, and supplies valid original vertex IDs. Chunked diagnostics access logical core label values in P without allocating every row.

## CPU search implementations

Both searches use materialized core labels. They load existing values from
the index or compute induced distances when given topology-only metadata.
Each instance owns its mutable metric and search state. An update validates
the full batch and keeps the last assignment for each road. Reset restores
the original weights and labels.

- `CpuAlgorithm::ReferenceLabelSearch` (default, `cpu-reference-ls`) tracks
  individual vertex and ancestor-column pairs. It finds labels affected by
  increases along old shortest paths and propagates decreases from improved
  endpoints.
- `CpuAlgorithm::ParetoSearch` (`cpu-reference-ps`) searches from both ends
  of each changed road. Each path carries the ancestor prefix shared by every
  vertex along it. A shorter path settles the columns it covers. A longer
  path can still contribute to a deeper column when it has a wider prefix.
  The search marks ties for increases and propagates strict improvements
  for decreases.

Both methods repair the union of invalidated labels after all increases.
The repair starts at unaffected neighbors and propagates through invalidated
entries. Pareto Search then applies decreases one road at a time so that
each traversal can use improvements from earlier roads in the batch.
See [algorithm provenance](third-party.md) for the original methods.

## Separator tree and bottom-up maintenance

The deeper endpoint's bag owns each core road. Its other endpoint is in the same bag or the boundary. A parent represents each child solely by its boundary summary because paths enter or exit the child through its boundary. The bottom-up pass assembles each regional interface matrix by taking minima over owned road weights and child boundary summaries.

Reverse-order block elimination updates the bag block D to compute its unrestricted closure C. Each pivot's suffix snapshot is taken before the pivot step, while only later vertices can be intermediates. Final T uses the snapshots so that paths through earlier vertices do not enter the label for the current hub. Min-plus products compute the boundary-to-bag block X and boundary summary Y from C and the original cross block.

The GPU advances by depth. Small nodes share a thread block across independent warps. Larger nodes use a block with a shared or global workspace. Barriers protect each pivot's reads and writes. CUDA Graphs reuse launches for compatible core and forest batch sizes and recomputation mode. Switching incremental notification policy discards graphs captured for the previous policy.

## Top-down propagation and query recovery

Top-down propagation combines X with finalized ancestor boundary rows and copies T for bag columns. Boundary rows depend only on boundary rows, so partial materialization (P) stores their complete dependency closure. Omitted rows use the same recurrence at query time. Direct recovery scans the common prefix. Grouped recovery sorts by LCA, deduplicates 32-column recovery tiles, and bisects a range if tile demand exceeds the cache capacity. It lazily allocates the cache and reuses its storage. Recovered values are computed again with each query batch.

The upward dirty queue stops propagating to a parent when Y is unchanged. A change elsewhere in M still invalidates local labels. Push marks consumer columns when entries change. Pull reads boundary-row change words after ancestor depths finish. Downward warps process consecutive columns for coalesced access and reuse cross-block values staged in shared memory.

## Peeled vertices and bounds

Degree-one peeling keeps anchors in each component. For distinct core attachments, add the two attachment distances to the core distance. Within one tree, the LCA gives the common root prefix to subtract twice. Attachment distances use 64-bit arithmetic and subtree deltas on Euler intervals.

`INF` equals 2^30 - 1. Distance cells are unsigned 32-bit integers. Min-plus sums check a widened sum before saturation. Finite distances at or above the sentinel share the unreachable representation. Exact labels require their restricted distances below the sentinel. Queries with short answers can remain exact even if other candidates saturate. Flattened offsets are 64-bit. Initial peeling offsets must fit within `UINT32_MAX`.

## Migration

Use `graft`, `graft_cpu`, and `graft_gpu` with the `graft` C++ namespace.
The `graft/detail/` headers expose implementation internals. Recompile C++
clients when changing linked releases. CLI arguments, benchmark CSV fields
and binary formats retain their existing definitions. See
[historical build interfaces](../compat/README.md) for code using the original
include paths or linked archive names.
