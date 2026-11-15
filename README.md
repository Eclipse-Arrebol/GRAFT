# Stable Tree Labels

Exact shortest-path labels on a topology-only separator tree, with CPU reference
checks and optional CUDA maintenance. The graph has positive integer road weights;
updates change existing roads and leave the topology fixed.

The index stores induced-subgraph distances to ancestor separators, including the
suffix domain inside each ordered bag. It does not construct road shortcuts.
Pendant degree-one forests use Euler intervals, a Fenwick tree, and binary lifting.

## Features

- A single deterministic builder: iterative degree-one contraction, balance 0.20,
  leaf size 16, one BFS axis, and a four-axis retry when pinned terminals touch.
- All labels or only boundary rows (`P`), with direct construction of either form.
- Explicit full, incremental push, and incremental pull GPU updates. There is no
  automatic dispatch policy.
- Direct queries and LCA-grouped, deduplicated tile expansion with a configurable
  cache budget. All-label queries keep the same direct kernel for either method.
- 64-bit label and matrix offsets, grouped bag rows, and a global-memory closure
  path for nodes that exceed shared memory.
- A CPU Schur/Floyd oracle and exhaustive small-graph Dijkstra tests.

## Build

A CPU build needs CMake 3.24+, a C++20 compiler, Python 3 for data/test scripts, and
zlib development headers. CUDA is not needed for configuration, building, or CPU tests.

```sh
cmake -S . -B build_cpu -DCMAKE_BUILD_TYPE=Release -DSTL_ENABLE_CUDA=OFF
cmake --build build_cpu -j
ctest --test-dir build_cpu -L cpu --output-on-failure
```

For CUDA, provide a CUDA toolkit with CUB and a supported compiler. Architectures
are configurable; use the architecture of the device that will run the index.

```sh
cmake -S . -B build_gpu -DCMAKE_BUILD_TYPE=Release \
  -DSTL_ENABLE_CUDA=ON -DSTL_CUDA_ARCHITECTURES=120
cmake --build build_gpu -j
ctest --test-dir build_gpu -R '^gpu$' --output-on-failure
ctest --test-dir build_gpu -L memcheck --output-on-failure
ctest --test-dir build_gpu -L racecheck --output-on-failure
```

The sanitizer tests are separate CTest labels. They force the global-memory
upward path, bags larger than 36, row grouping, push/pull updates, and cache splitting.
Run GPU tests serially when a device is shared. An external runner can provide
resource monitoring and mutual exclusion; none is embedded in this library.

## Quick start

Normalized graphs are text: `vertex_count road_count`, followed by zero-based
`u v weight` roads. `prepare` also reads DIMACS distance `.gr` and `.gr.gz`, converts
to undirected roads, keeps the minimum parallel-arc weight, sorts endpoints, removes
self arcs, and retains every vertex.

```sh
build_cpu/stl prepare graph.txt data/generated/demo
build_cpu/stl check data/generated/demo/metadata.bin
build_gpu/stl update-bench data/generated/NY/metadata.bin data/ny_cases.txt p pull 3
build_gpu/stl query-bench data/generated/NY/metadata.bin data/generated/NY/queries.bin \
  p grouped_cache 3 67108864
```

`prepare` writes `metadata.bin` and `tree.structure`, without constructing a full
label array. `generate` takes the supplied NY case file as a naming/size template:

```sh
build_cpu/stl generate data/generated/NY/metadata.bin data/generated/NY data/ny_cases.txt
```

The generator is for road benchmarks with at least 4096 roads. It uses
`std::mt19937(20261103)`, sorted no-replacement road pools, CSR BFS incident-road
prefixes, and updates of `max(1, old_weight/4)`. The independent 4096 pool uses seed
20265199. Mixed batches alternate increases and decreases. Query generation uses
seed 20261115 and original vertex IDs. The historical NY 20 cases are included
unchanged; the data script selects them for NY instead of claiming to recover
its original sampling RNG state.

Tools emit CSV. `update-bench` and `query-bench` warm up before measured rounds.
`check` compares all matrices and labels with the CPU oracle; it is intentionally
expensive. Timing excludes reference checks. Tools can be wrapped externally:

```sh
build_gpu/stl --wrapper-command 'my-wrapper --' update-bench INDEX CASES p pull 3
```

## C++ interface

Link `stl_cpu` for metadata and references, and `stl_gpu` for CUDA. Headers are under
`include/graft/stl`. Metadata must outlive the GPU object.

```cpp
#include "graft/stl/index_data.hpp"
#include "graft/stl/gpu.hpp"

auto data = stl::build(stl::load_graph("graph.txt"));
stl::save(data, "metadata.bin");
// Alternatively: auto data = stl::load("metadata.bin");

stl::GpuOptions options;
options.cache_budget_bytes = 64ULL << 20;
stl::GpuIndex index(data, stl::Materialization::BoundaryRows, options);
index.update(batch, stl::UpdateMode::IncrementalPull);
auto answers = index.query(queries, stl::QueryMethod::GroupedCache);
auto memory = index.memory_report();
```

Other update modes are `Full` and `IncrementalPush`; the other query method is
`Direct`. `Materialization::All` uses the same interface. A zero cache budget
preserves the source implementation's device-memory/256 default. Set an explicit
budget for comparisons. The cache arena is allocated on the first grouped query
and reused, with no reuse of expanded values across calls or update versions.

Calls complete synchronously. Queries must use valid original IDs; concurrent
updates/queries need caller synchronization. Batches contain assignments to existing
roads; duplicate assignments use the last value. The query capacity is 1M per call.
Distances saturate at `stl::INF`; finite answers require representable distances.
Vertex IDs remain 32-bit, label offsets are 64-bit, and per-row columns stay 32-bit.
The builder preserves the source's initial pendant-offset check against UINT32_MAX.
There is no topology update API.

`memory_report()` lists requested application allocations for the index and query
arenas; it excludes CUDA context/driver/Graph internals and temporary diagnostic
buffers. Diagnostic methods support chunked downloads and logical-slot checks
without allocating all labels for P.

## Data preparation

`scripts/data.py` supports NY, BAY, COL, FLA, CAL, E, W, CTR, and USA distance graphs.
It uses only the declared official DIMACS URL and verifies SHA256 before preparing.

```sh
python3 scripts/data.py NY --tool build_cpu/stl
python3 scripts/data.py NY --archive ORIGINAL_ARCHIVE --tool build_cpu/stl
```

The historical official endpoints may be unavailable. Failures stop with manual
placement instructions; the script never substitutes a topology mirror or unit
weights. `data/dimacs.json` locks the five original archives available in the source
research record (NY, FLA, CAL, E, W). BAY/COL/CTR/USA require an explicit trusted
`--sha256` until original archives and verified checksums are supplied:

```sh
python3 scripts/data.py USA --archive ORIGINAL_ARCHIVE --sha256 TRUSTED_SHA256 \
  --tool build_cpu/stl
```

Generated archives and indexes are ignored. `input_manifest.json` records the
archive checksum, source, and seeds. The checksum overrides are explicit and logged.

## Optional author adapter and provenance

No upstream STL source is redistributed. `src/author.cpp` is an adapter only.
To compile it, supply an external unmodified checkout matching
`data/author_sources.json`, and enable `STL_ENABLE_AUTHOR`. The option is off by
default. This option also requires Boost headers and Threads. A nonstandard header
location can be passed as `STL_BOOST_INCLUDE`. The adapter requires materialized CPU
labels and is intended for checks.

The degree-one routine is an independent implementation of the contraction rule
in the [author STL implementation](https://github.com/mufarhan/stable_tree_labelling),
including the condition that avoids contracting a component completely. The
external repository has no LICENSE file in the inspected pinned checkout. This
repository's license selection is pending; no LICENSE file is included yet.

## Reproducing paper experiments

Reserved for the paper experiment branch. It will record the release commit,
inputs, commands, and evidence manifests. Experimental wrappers and results do not
belong to this release tree.
