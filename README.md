# GRAFT

**Fast GPU Maintenance of Tree Labels for Dynamic Road Networks**

GRAFT answers exact shortest-distance queries on undirected road graphs whose
edge weights change in batches. It builds a separator tree once, uses dense
interface matrices to maintain its labels, and can recover omitted labels on
demand. The CPU build provides topology preparation and an independent reference
implementation for correctness checks.

## Key features

- Fixed-topology preprocessing with degree-one peeling and a separator tree.
- Full materialization (**All**) or boundary-row partial materialization (**P**).
- Full recomputation, incremental push, and incremental pull on a single GPU.
- Direct and grouped query recovery for P, with a configurable tile cache.
- Small-graph checks against Dijkstra and separate generic and paper input generators.

## Repository structure

| Path | Contents |
| --- | --- |
| [include/graft/](include/graft/) | Public C++ headers and private implementation headers in `detail/` |
| [src/core/](src/core/) and [src/io/](src/io/) | Separator metadata, peeled forests, graph IO, and workload parsing |
| [src/cpu/](src/cpu/) and [src/gpu/](src/gpu/) | CPU reference and CUDA index implementations |
| [compat/](compat/) | Optional source and build compatibility for historical experiment drivers |
| [tools/](tools/) | CLI and paper workload generator |
| [tests/](tests/) | CPU, CLI, and optional CUDA correctness tests |
| [examples/](examples/) | A seven-vertex graph, updates, queries, and runnable examples |
| [scripts/](scripts/) and [data/](data/) | DIMACS acquisition, checksums, and the legacy NY case template |
| [docs/](docs/) | File formats, algorithm notes, experiment mapping, and dependency provenance |

## Requirements and build

Use Linux with CMake 3.24+, a C++20 compiler, and zlib development headers.
Python 3 enables the data script and CLI test. CUDA builds also need a compatible
NVIDIA driver, the CUDA Toolkit with CUB, and a host compiler supported by NVCC.

### CPU only

```sh
cmake -S . -B build_cpu -DCMAKE_BUILD_TYPE=Release -DGRAFT_ENABLE_CUDA=OFF
cmake --build build_cpu -j2
ctest --test-dir build_cpu -L cpu --output-on-failure
```

### CUDA

```sh
cmake -S . -B build_gpu -DCMAKE_BUILD_TYPE=Release \
  -DGRAFT_ENABLE_CUDA=ON -DGRAFT_CUDA_ARCHITECTURES=120
cmake --build build_gpu -j2
```

Replace `120` with the compute capability of your target GPU without the decimal
point. The loadable code must match the execution device and the toolkit must
support that target. Use `native` when a supported build GPU is visible, or use
a quoted semicolon-separated list for multiple architectures. A toolkit default
can also be selected through `CMAKE_CUDA_ARCHITECTURES` on a fresh build.
Use separate build directories for CPU and CUDA. To omit tests or examples, set
`GRAFT_BUILD_TESTS=OFF` or `GRAFT_BUILD_EXAMPLES=OFF`.

## Quick start

```sh
build_cpu/graft prepare examples/roads.txt build_cpu/tiny
build_cpu/graft check build_cpu/tiny/metadata.bin
build_cpu/graft_demo examples/roads.txt examples/cases.txt examples/queries.txt
```

The demo applies each case to the original metric, verifies the expected distances,
and restores the original road weights. It compares GRAFT's CPU implementations
of Label Search and Pareto Search using the bundled graph. The CUDA example
runs the same cases using P/Pull and checks both query methods.

```sh
build_gpu/graft_demo_gpu examples/roads.txt examples/cases.txt examples/queries.txt
```

| Metric | 0 to 2 | 0 to 3 | 3 to 4 | 0 to 6 | 5 to 6 | 4 to 4 |
| --- | ---: | ---: | ---: | --- | ---: | ---: |
| Initial | 7 | 9 | 11 | INF | 7 | 0 |
| Increase | 10 | 12 | 16 | INF | 7 | 0 |
| Decrease | 2 | 4 | 11 | INF | 7 | 0 |
| Mixed | 10 | 11 | 5 | INF | 7 | 0 |

The CPU instructions and candidate source archive were tested on Linux with GCC
13.3 and zlib 1.3. CUDA compilation was qualified with CUDA 13.2 for architecture
120. See the verification record in [Reproducing experiments](docs/reproducibility.md).

## Data preparation

The graph reader accepts normalized plaintext and DIMACS shortest-path `.gr`
or `.gr.gz`. Use `vertex_count road_count` followed by zero-based
`u v weight` rows for plaintext. DIMACS uses one-based arc endpoints.
GRAFT canonicalizes endpoint pairs, drops self-loops, keeps the cheapest parallel
arc, and preserves isolated vertices.

```sh
python3 scripts/data.py NY --tool build_cpu/graft --workload paper
python3 scripts/data.py NY --archive /path/to/USA-road-d.NY.gr.gz \
  --tool build_cpu/graft --workload paper
```

The first command depends on availability of the official download. The second
accepts a verified local archive. For data counts, archive recovery, and file
formats, see [Data and formats](docs/inputs.md).

## Index construction

`graft prepare INPUT OUTPUT_DIR` writes `metadata.bin` and `tree.structure`.
The builder peels degree-one vertices and builds a deterministic separator tree
with balance 0.20 and leaf threshold 16. The GPU constructor builds matrices and
labels directly in All or P from this metadata. P stores the boundary-row union
and retains the matrices needed to recover other rows.

## Batch maintenance

```sh
build_gpu/graft update-bench build_cpu/tiny/metadata.bin examples/cases.txt p pull 3
```

Cases specify the name, number of updates, and `u v new_weight restore_weight`
per road. Assignments use original vertex IDs. Full recomputes the index. Push
notifies consumers of changed label columns. Pull reads change words from the
regions' boundary rows. Choose `all` or `p` and `full`, `push` or `pull` explicitly.
The driver runs one warm-up and the requested number of measured synchronous
updates per case. Restoration occurs outside the timer.

## Distance queries

```sh
build_gpu/graft query-bench build_cpu/tiny/metadata.bin examples/queries.txt \
  p grouped_cache 3 67108864
```

Text queries have a count followed by `source target` pairs in original ID space.
Direct recovers missing entries as it scans the common label prefix. Grouped
sorts by LCA and reuses expanded tiles within bounded chunks. All uses the
direct kernel for both selectors. The optional cache budget is in bytes.
Use 67,108,864 for the paper's 64 MiB tile budget. Zero uses total GPU
memory divided by 256, rounded down to a multiple of 256 bytes. Each tile
occupies 128 bytes. Query timing includes transfers and synchronization.

Run the CUDA commands when the device is available.
`query-bench` reports the peak bytes requested by GRAFT allocations, including
query workspaces allocated by the selected method. CUDA context, driver and graph
internals, and diagnostic buffers are outside that total. It differs from VRAM
sampled by a device monitor.

## Correctness tests

```sh
ctest --test-dir build_cpu -L cpu --output-on-failure
ctest --test-dir build_gpu -R '^(gpu|example_gpu)$' --output-on-failure
```

The CUDA suite compares All and P, all three maintenance modes, and both query
methods with CPU reference results. CPU tests compare induced labels and
all-pairs distances on synthetic graphs. CUDA memcheck and racecheck tests are
registered when CMake finds `compute-sanitizer`. Run device tests only when the
GPU is available under your environment's shared-resource rules.

## Reproducing experiments

[Reproducibility](docs/reproducibility.md) maps the draft to public entry points,
archived experiment drivers, parameters and missing dependencies. The tiny
example runs hand-written cases. `generate` creates generic benchmark workloads
and needs at least 4,096 roads. `generate-paper-inputs` creates the paper's
standalone seeded update and random-query inputs.

## C++ API

Link `graft_cpu` for graph input, topology metadata, CPU maintenance, and
reference checks. The following example uses the bundled graph.

```cpp
#include <graft/index_data.hpp>

int main() {
    auto data = graft::build(graft::load_graph("examples/roads.txt"));
    graft::PrunedCpuIndex index(data, graft::CpuAlgorithm::ParetoSearch);
    index.update({{1, 2, 8}});
    return index.query(0, 2) == 10 ? 0 : 1;
}
```

Omit the algorithm argument to use Label Search. Both CPU searches store all
core labels. Keep `data` alive for the lifetime of the index.

Link `graft_gpu` for CUDA updates and queries. The public headers include
`graft/graph.hpp`, `graft/separator_tree.hpp`, `graft/index_data.hpp`,
`graft/maintenance.hpp`, `graft/query.hpp`, and `graft/gpu.hpp`. See
[Implementation](docs/implementation.md) for details and
[historical build interfaces](compat/README.md) for older drivers.

## Troubleshooting

- If no CUDA compiler is found, point `CUDACXX` to a supported NVCC when
  configuring a fresh build. For an unsupported compute capability, select one
  supported by both the target GPU and the toolkit.
- For a failed DIMACS download, use `--archive` with the original compressed
  distance payload. The checksum is checked before preprocessing.
- For small graphs, use explicit cases and queries as shown above. The paper
  generator needs at least 16,384 eligible roads and a sufficiently large BFS pool.
- For memory pressure, try P with direct recovery. For grouped recovery, increase
  the tile budget if a single query cannot fit or choose direct recovery.

## Citation

Use the manuscript title, *GRAFT: Fast GPU Maintenance of Tree Labels for
Dynamic Road Networks*, and identify the exact source revision in any
reproduction record. Bibliographic metadata will follow the manuscript.

## License and acknowledgments

Copyright © 2026 GRAFT contributors. All rights reserved.

You may download, run, and modify the original GRAFT source code locally for
non-commercial academic research or non-commercial reproduction of the
results reported in the paper. Commercial use and redistribution require
prior written permission from the copyright holders. See [LICENSE](LICENSE)
for the full terms.

If you use GRAFT in your research, please cite the paper listed under
[Citation](#citation).

GRAFT uses zlib and optionally the NVIDIA CUDA Toolkit. Third-party software
and datasets remain subject to their own terms. GRAFT implements both CPU
search methods locally. For the original Stable Tree Labelling paper and
historical baseline, see
[Third-party dependencies and provenance](docs/third-party.md).
