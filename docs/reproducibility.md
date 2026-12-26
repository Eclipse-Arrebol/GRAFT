# Reproducing experiments

The public package covers the GRAFT-GPU algorithm, standalone input generation,
generic timings, and small-graph correctness checks. The manuscript's full
experiment suite has additional drivers, baselines, and evidence. Use the
frozen inputs and each job's source identity when comparing manuscript figures
with new measurements. The manuscript is a draft.

## Input and evidence identities

- The standalone research release is `48f075395663bdea732924e661ec3b461a3f85c3`.
  The experiment wrapper commit is `a15abde01f901cebca1fd08f2d6533a702474f22`.
  Subsequent experiment-specific drivers were snapshotted in the evidence
  bundles. The wrapper commit alone does not identify those binaries.
- **Example** uses the small files in [examples](../examples/), including
  explicit restoration weights. It is a functional check.
- **Generic benchmark** uses `graft generate`, a legacy case-name/size
  template and at least 4,096 roads. Update pools use `mt19937` seeds
  20261103 and 20265199. Queries use 20261115 and modulo sampling. The NY data
  helper retains the historical 20 cases from [data/ny_cases.txt](../data/ny_cases.txt).
  These cases are distinct from the final seeded sweep.
- **Paper standalone inputs** use `graft generate-paper-inputs`. It ports the
  input-only portion of `experiments/night_driver.cpp`. On frozen NY metadata
  the generated cases, queries and probes match the original files byte for byte.
  Match input fingerprints on other graphs before claiming exact replay.
  C++ library implementations can differ in distribution and shuffle results.

## Standalone update and random-query inputs

```sh
python3 scripts/data.py NY --archive /path/to/USA-road-d.NY.gr.gz \
  --tool build_cpu/graft --workload paper --output data/generated/NY-paper
build_gpu/graft update-bench data/generated/NY-paper/metadata.bin \
  data/generated/NY-paper/cases.txt p pull 3
build_gpu/graft query-bench data/generated/NY-paper/metadata.bin \
  data/generated/NY-paper/queries.bin p direct 3
```

The CPU input generation path is qualified with the pinned NY archive. The
CUDA commands show how to replay the inputs through the generic benchmark.
They require a CUDA device and appropriate memory and resource admission.

Paper seeds are 104729, 130363, 155921, 181081, and 206369. For each seed,
sample 16,384 unique eligible original roads, then shuffle the sorted IDs
before taking nested uniform prefixes. For BFS, sample a start using the same
RNG after constructing the uniform pool. Traverse incident roads in CSR order,
retrying up to 128 starts. A road is eligible if both weight directions are
valid and change the metric. Each selected weight is adjusted by
`max(1, floor(weight / 4))`. Batch sizes are 1, 4, 16, 64, 256, 1024,
4096, and 16384, with mixed at 256 and 4096. Mixed signs alternate in road-ID
order. The result is 36 cases per seed. The query generator uses seed 20261115
and uniform original IDs for one million pairs. The 64 probes use the first
four sources and the first 64 destinations.

For paper update timings, the guarded driver verifies 64 original-road
Dijkstra probes after updates and verifies the restored snapshot. It warms each
case once and measures three rounds on the restored initial metric, taking the
median of the five per-seed medians for each workload. End-to-end wall time
includes update normalization, transfers, core and forest maintenance, and
synchronization. Initialization, restoration, resource checks and oracle work
are outside the interval. The generic driver implements the synchronous timer
and restore loop. Paper comparison also needs matched input hashes, sample-level
admission, and the original oracle checks.

The NY input fingerprints below use the frozen topology and the qualified
Linux toolchain.

| File | SHA-256 |
| --- | --- |
| cases.txt | `67483b60076734dc615f0e7316d57afa87cdb9c289f64147a18adddfa4e21b3b` |
| queries.bin | `06740f57152b25a07a6d51f7458b7ce9aa99869ed5fb1fbc5dc14e7bde7672a7` |
| probes.bin | `29353cfc4c84c8a10b3dc8bf1cc3be9f3d8b0f1d64ec67283ccafa953f228bce` |

## Mapping to the manuscript

| Evaluation | Public entry and scope | Formal experiment dependencies |
| --- | --- | --- |
| Separator structure and core/forest statistics | `graft prepare` builds the canonical threshold-16 tree on all nine distance graphs and prints graph, core, and logical label counts. | Use the frozen metadata and tree fingerprints. Leaf-size sensitivity needs the separate tree sweep and its alternate leaf sizes. |
| Maintenance curves, large-batch table, update direction, All/P and Full/Push/Pull | `update-bench` accepts the paper's standalone cases. Apply the seed hierarchy above. | `night_driver.cpp` and the weighted extension record probe answers, admission, wall times, per-stage events, and aggregation. DHL, CTL, G2H, and author STL comparison rows need their own qualified versions and adapters. |
| Random and hotspot queries | `query-bench` runs Direct or Grouped against input pairs and checks repeatability. | Standalone timing warms once, measures three synchronous rounds including transfers, and checks every answer against the frozen oracle. Use `p1_05_queries` inputs for Zipf(1.1), 4,096 hotspots, seed 20261124, and a 64 MiB cache. Query-size curves require identical workload prefixes and baseline drivers. |
| Block elimination ablation | The optimized kernel ships; there is no public naive comparison selector. | `t1_block_elim_ablation/ablation.cu` compares with full-interface elimination at a fixed tree and 99 KiB threshold. NY, CAL, W, USA. One warm-up and three samples per seed, median of seed medians. CUDA events time the upward pass; synchronous API time gives end-to-end results. |
| Boundary pruning ablation | Y-change pruning is enabled in incremental maintenance. Full recomputation changes both passes and is a different comparison. | `gpu/completion` contains the paired queue variants, fixed inputs, state checks, region counts, and timing wrapper. The paired branch uses NY, E and weighted USA, with the archived per-seed cases and separate count runs. Reproduction requires the qualified comparison code and evidence. |
| GPU allocation and capacity | `memory_report()` exposes requested bytes. `query-bench` reports the requested peak including the selected query path. | `f4_vram_breakdown/memory.cpp` provides the five-class allocation ledger. Device-wide sampling, 24/40 GiB capacity simulation and G2H need dedicated harnesses and a suitable GPU. Keep allocator totals separate from sampled VRAM. |
| E/USA attribution and baseline trade-offs | GRAFT-GPU standalone inputs, modes, and timing are available. | `f1_cch_and_cpu_attribution` contains parallel GRAFT-CPU, CCH, admission, and separate calibrated baselines. The public CPU reference has a different purpose and execution model. |
| Interleaved arrival-rate sweep | The public API supports ordered update and query calls. | `f2_interleaved_rate_sweep` needs its FIFO scheduler, frozen mixed traces, baseline adapters, and queue aggregation. Each cycle is 4,096 updates then 4,096 queries. Five warm-up cycles, up to 50 measured cycles, random phase seed 20261126, nearest-rank batch P95 including wait. |

Archive names for provenance are `night_20261115_overnight`,
`chapter8_completion_20261124`, `rebuttal_vldb2027_20261125`,
`final_round_vldb2027_20261126` and `paired_extra_20261220`.
Those separate evidence bundles contain original inputs, source/build
identities, raw logs, and aggregation outputs.

## Candidate verification

The naming refactor was built with CMake 3.28, GCC 13.3 and zlib 1.3.
The CPU CTest suite and README quick start passed. Twelve fixed-seed synthetic
graphs produced identical separator files, metadata and materialized index
caches before and after the refactor. The same initial, increase, decrease and
mixed batches matched full Dijkstra on every vertex pair. Old and new builds
loaded each other's serialized files. A previous qualification used the pinned
NY archive for the paper input generator.

The CUDA build at `eff50e9` passed all seven CTest checks on an NVIDIA RTX
PRO 5000 Blackwell with NVCC 13.2 and compute capability 12.0. The GPU tests
covered All and P, Full, Push and Pull updates, Direct and Grouped queries,
and Compute Sanitizer memcheck and racecheck.

A short regression check compared `4eacfb0` and `eff50e9` on the same shared
GPU. Both builds matched the archived NY answers for the first 100,000 random
queries and all 64 probes after each tested update and restoration. The check
used uniform batches from seed 104729. Other processes shared the device,
so the timings are excluded from the paper results.
