# Third-party dependencies and provenance

| Dependency | Use | License or status |
| --- | --- | --- |
| zlib | Graph and gzip reading | [zlib license](https://www.zlib.net/zlib_license.html) |
| CUDA Toolkit and runtime | GPU compilation and execution | [NVIDIA Toolkit terms and component notices](https://docs.nvidia.com/cuda/eula/index.html) |
| CUB from the toolkit | GPU sorting and scans | [NVIDIA CCCL license and notices](https://github.com/NVIDIA/cccl/blob/main/LICENSE) |
| Boost headers, system Threads | Optional author STL adapter | [Boost Software License 1.0](https://www.boost.org/LICENSE_1_0.txt) for Boost |
| DIMACS road graphs | External evaluation input | [Challenge dataset source](https://www.diag.uniroma1.it/~challenge9/download.shtml) |

The source package uses installed dependencies and excludes their source and binaries. Any future binary distribution requires checking which components and notices it ships.

## Optional author STL adapter

The [pinned STL author tree](https://github.com/mufarhan/stable_tree_labelling/tree/5a9f96c3ea17d89d98af8b0a86297f40e460979d) contains no standalone license file. Consult the authors before redistributing their implementation. This package builds without it by default. `src/author.cpp` marshals materialized CPU labels into upstream types and calls upstream Pareto Search or Label Search. Set `STL_ENABLE_AUTHOR=ON` and `STL_AUTHOR_DIR` for a separate local checkout. If Boost is installed outside the compiler search path, pass `STL_BOOST_INCLUDE`. CMake checks four source and header digests against [the pinned manifest](../data/author_sources.json). The author's graph has process-global state, so the adapter limits use to one live instance.

The initial standalone tree derives from GRAFT research snapshot `ca983411aa7e3cb46af6dc2a12b2b07042f48c6c`. The CUDA engine and query files match the corresponding phase-2 research sources after identifier normalization. The degree-one peeling routine implements the STL contraction rule using its own round and forest representation. GRAFT's interface matrix maintenance is separate from STL Pareto Search. Maintainers should confirm ownership and permissions for inherited research code.

## GRAFT license

The maintainers will choose the license. [MIT](https://opensource.org/license/mit) and [BSD-3-Clause](https://opensource.org/license/bsd-3-clause) offer permissive terms with notice requirements. [Apache-2.0](https://www.apache.org/licenses/LICENSE-2.0) also includes an express contributor patent grant. [GPL-3.0](https://www.gnu.org/licenses/gpl-3.0.en.html) applies reciprocal distribution terms. The decision should cover contributor rights, third-party code, dataset fixtures, and the intended distribution model.
