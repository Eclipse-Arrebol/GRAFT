# Implementation

## Public C++ interface

Include `graft/index_data.hpp` for graph IO and topology metadata and `graft/input.hpp` for case and query parsers. Link `graft_cpu`. `graft/reference.hpp` exposes a dense CPU oracle that rebuilds after updates. `graft/cpu.hpp` wraps the legacy label-search and optional external STL reference paths. The paper's parallel GRAFT-CPU lives in the experiment sources.

Include `graft/gpu.hpp` and link `graft_gpu` to maintain labels on CUDA. See [the compiled example](../examples/demo.cpp) for construction, updates, and both query methods. Metadata must outlive the index. CUDA calls complete synchronously. The caller serializes access to a shared index, keeps CUDA device 0 active in the process-visible device list, and supplies valid original vertex IDs. Chunked diagnostics access logical core label values in P without allocating every row.

## Topology and upward pass

The deeper endpoint's bag owns each core road. Its other endpoint is in the same bag or the boundary. A parent represents each child solely by its boundary summary because paths enter or exit the child through its boundary. The upward pass assembles the interface matrix by taking minima over owned weights and child summaries.

Block elimination updates the bag block D in reverse bag order to compute its unrestricted closure C. Each pivot's suffix snapshot is taken before the pivot step, while only later vertices can be intermediates. Final T uses the snapshots so that paths through earlier vertices do not enter the label for the current hub. Min-plus products compute the boundary-to-bag block X and boundary summary Y from C and the original cross block.

The GPU advances by depth. Small nodes share a thread block across independent warps. Larger nodes use a block with a shared or global workspace. Barriers protect each pivot's reads and writes. CUDA Graphs reuse launches for compatible core and forest batch sizes and recomputation mode. Switching incremental notification policy discards graphs captured for the previous policy.

## Downward pass and queries

The downward pass uses X with finalized ancestor boundary rows and copies T for bag columns. Boundary rows depend only on boundary rows, so P maintains their complete dependency closure. Omitted rows use the same one-step recurrence at query time. Direct scans the common prefix. Grouped sorts by LCA, deduplicates the 32-column recovery tiles, and bisects a range if tile demand exceeds the cache capacity. It lazily allocates the cache and reuses its storage. Recovered values are computed again with each query batch.

The upward dirty queue stops propagating to a parent when Y is unchanged. A change elsewhere in M still invalidates local labels. Push marks consumer columns when entries change. Pull reads boundary-row change words after ancestor depths finish. Downward warps process consecutive columns for coalesced access and reuse cross-block values staged in shared memory.

## Peeled vertices and bounds

Degree-one peeling keeps anchors in each component. For distinct core attachments, add the two attachment distances to the core distance. Within one tree, the LCA gives the common root prefix to subtract twice. Attachment distances use 64-bit arithmetic and subtree deltas on Euler intervals.

`INF` equals 2^30 - 1. Distance cells are unsigned 32-bit integers. Min-plus sums check a widened sum before saturation. Finite distances at or above the sentinel share the unreachable representation. Exact labels require their restricted distances below the sentinel. Queries with short answers can remain exact even if other candidates saturate. Flattened offsets are 64-bit. Initial peeling offsets must fit within `UINT32_MAX`.

## Migration

Use `graft`, `graft_cpu` and `graft_gpu`, headers under `graft/...`, and the `graft` namespace. In a new build directory, `STL_ENABLE_CUDA`, `STL_BUILD_TESTS`, and `STL_CUDA_ARCHITECTURES` seed equivalent `GRAFT_*` options. CMake aliases allow in-project links to `stl_cpu` and `stl_gpu`. Builds create the legacy executable and archive filenames used by scripts. Legacy headers forward to the new headers and preserve `stl::` through a namespace alias. Recompile C++ clients because the namespace changes linked symbols. The `detail` headers are implementation interfaces.

Existing CLI arguments, benchmark CSV fields, and binary formats are available under both executable names. External author options retain the STL spelling.
