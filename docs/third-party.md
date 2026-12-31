# Third-party dependencies and provenance

| Dependency | Use | License or status |
| --- | --- | --- |
| zlib | Graph and gzip reading | [zlib license](https://www.zlib.net/zlib_license.html) |
| CUDA Toolkit and runtime | GPU compilation and execution | [NVIDIA Toolkit terms and component notices](https://docs.nvidia.com/cuda/eula/index.html) |
| CUB from the toolkit | GPU sorting and scans | [NVIDIA CCCL license and notices](https://github.com/NVIDIA/cccl/blob/main/LICENSE) |
| DIMACS road graphs | External evaluation input | [Challenge dataset source](https://www.diag.uniroma1.it/~challenge9/download.shtml) |

The source package uses installed dependencies and excludes their source and binaries. Any future binary distribution requires checking which components and notices it ships.

## Stable Tree Labelling and historical comparisons

Stable Tree Labelling (STL), including Label Search and Pareto Search, is
described by Henning Koehler, Muhammad Farhan, and Qing Wang in
[*Stable Tree Labelling for Accelerating Distance Queries on Dynamic Road Networks*](https://openproceedings.org/2025/conf/edbt/paper-127.pdf)
(EDBT 2025).

The [pinned STL author tree](https://github.com/mufarhan/stable_tree_labelling/tree/5a9f96c3ea17d89d98af8b0a86297f40e460979d)
contains no standalone license file. The release excludes upstream source
files and binaries. Obtain permission from the authors before redistributing
their implementation.

GRAFT implements Label Search and Pareto Search in C++ using its own graph,
label storage and batch repair code. The implementation follows the search
principles in Section 5 of the paper. Both methods build with the standard
CPU target. The [pinned manifest](../data/author_sources.json) identifies
the authors' implementation used in historical experiments. Report new CPU
runs under the GRAFT method names documented in [Implementation](implementation.md).
The archived author timings refer to the pinned upstream implementation.

The initial standalone tree derives from GRAFT research snapshot
`ca983411aa7e3cb46af6dc2a12b2b07042f48c6c`. The degree-one peeling routine
implements the author STL contraction rule using GRAFT's round and forest
representation. GRAFT's regional interface matrix maintenance uses bottom-up
block elimination and top-down propagation. The release requires confirmation
of contributor rights for inherited research code.

## GRAFT license

The [GRAFT license](../LICENSE) covers the original GRAFT source code
for non-commercial academic research and reproducibility. It does not
grant rights to third-party software, datasets, or the upstream Stable
Tree Labelling implementation. Verify the provenance of dataset fixtures
before distributing them.
