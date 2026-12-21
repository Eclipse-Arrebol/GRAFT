#pragma once
#include "graft/index_data.hpp"
#include <memory>
#include <span>
namespace graft {
enum class Materialization { All, BoundaryRows };
enum class UpdateMode { Full, IncrementalPush, IncrementalPull };
enum class QueryMethod { Direct, GroupedCache };
struct GpuOptions {
    // Zero preserves the phase-2 default: device memory / 256, rounded down.
    Offset cache_budget_bytes = 0;
    // Test hooks. Zero uses the device opt-in shared memory budget.
    Offset shared_memory_limit_bytes = 0;
    U bag_rows_per_group = 16;
};
struct MemoryAllocation {
    std::string name;
    Offset bytes;
};
struct MemoryReport {
    Offset current_bytes = 0, peak_bytes = 0, maintenance_bytes = 0;
    Offset matrix_values = 0, stored_label_values = 0, logical_label_values = 0;
    std::vector<MemoryAllocation> allocations;
};
struct LabelLocation {
    VertexId vertex;
    U column;
};
/// Owns CUDA allocations for one metric on the current device.
/// IndexData must outlive the index. Calls complete synchronously and require
/// caller synchronization when sharing an index across threads.
class GpuIndex {
    struct Impl;
    std::unique_ptr<Impl> impl_;

  public:
    GpuIndex(const IndexData &data, Materialization storage, GpuOptions options = {});
    ~GpuIndex();
    GpuIndex(GpuIndex &&) noexcept;
    GpuIndex &operator=(GpuIndex &&) noexcept;
    /// Assign positive weights to existing roads using original vertex IDs.
    /// Repeated assignments use the last value. Invalid assignments throw.
    void update(const std::vector<RoadUpdate> &batch, UpdateMode mode);
    /// Return saturated distances in input order for up to one million pairs.
    /// Both endpoints must be valid original vertex IDs.
    std::vector<Weight> query(const std::vector<Query> &batch, QueryMethod method);
    /// Report requested device allocations in bytes, excluding CUDA internals.
    MemoryReport memory_report() const;
    // Diagnostics for checks, outside benchmark timing. Stored labels are compact B
    // rows for BoundaryRows. Logical slots can be gathered without materializing rows.
    void copy_matrices(Offset begin, std::span<Weight> output) const;
    void copy_stored_labels(Offset begin, std::span<Weight> output) const;
    std::vector<Weight> gather_labels(std::span<const LabelLocation> locations) const;
};
} // namespace graft
