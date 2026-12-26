# Historical experiment build interfaces

The public build exposes the `graft` executable, `graft_cpu` and `graft_gpu`
libraries, and headers under `include/graft/`. To rebuild an experiment that
uses original include paths or links archives by filename, use a separate
compatibility build directory.

```sh
cmake -S . -B build_compat -DCMAKE_BUILD_TYPE=Release \
  -DGRAFT_ENABLE_LEGACY_COMPAT=ON -DGRAFT_ENABLE_CUDA=ON \
  -DGRAFT_CUDA_ARCHITECTURES=120
cmake --build build_compat -j2
```

For a CPU-only client, omit the two CUDA settings. CMake provides the original
`stl_cpu` and, for CUDA, `stl_gpu` library aliases and adds the compatibility
include directory to their usage requirements. A full build or
`cmake --build build_compat --target stl` produces the original executable and
archive filenames alongside the canonical outputs.

For drivers compiled outside CMake, add `-Iinclude -Icompat/include` relative
to this repository and point the linker at the chosen build's archives. For
an unchanged GCC build script that accepts the release root and library
directory, set `CPLUS_INCLUDE_PATH` to the absolute `compat/include` path. The
compatibility headers cover the input, metadata, reference, and CUDA paths
used by the audited experiment drivers. They provide the original `stl::`
spelling and `CutTree` type name for source builds. Recompile callers against
the matching headers and libraries. Some historical scripts, including those
that build `night_driver.cpp`, hard-code the original checkout and build
directories. Use those original directories for an exact replay of the old
binaries and harness.

In a fresh compatibility build, the historical `STL_ENABLE_CUDA`,
`STL_BUILD_TESTS`, and `STL_CUDA_ARCHITECTURES` settings initialize the
corresponding GRAFT settings. Explicit GRAFT settings take precedence.

The original `AuthorLabelSearch` and `AuthorParetoSearch` enum values are
reserved so drivers such as `night_driver.cpp` can still build for other
workloads. Selecting either value throws an exception. Historical author
measurements require the archived build and its original dependencies.
For new runs, use `ReferenceLabelSearch` or `ParetoSearch` and report the
method name returned by `graft::algorithm_name`.
