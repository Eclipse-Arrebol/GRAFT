#pragma once
#include "graft/maintenance.hpp"
#include <memory>
namespace graft {
enum class CpuAlgorithm {
    ReferenceLabelSearch = 0,
    ParetoSearch = 3,
    // Reserved for historical drivers. These selectors require the original research build.
    AuthorLabelSearch = 1,
    AuthorParetoSearch = 2,
};
CpuAlgorithm default_cpu_algorithm();
const char *algorithm_name(CpuAlgorithm algorithm);

// The immutable index must outlive this instance. Topology-only inputs
// materialize their induced labels on construction and reset.
class CpuIndex {
    struct Impl;
    std::unique_ptr<Impl> impl_;

  public:
    explicit CpuIndex(const Index &index, CpuAlgorithm algorithm = default_cpu_algorithm());
    ~CpuIndex();
    CpuIndex(CpuIndex &&) noexcept;
    CpuIndex &operator=(CpuIndex &&) noexcept;
    UpdateResult update(const std::vector<RoadUpdate> &updates);
    U query(U source, U target) const;
    std::vector<U> query_batch(const std::vector<Query> &queries) const;
    std::vector<U> values() const;
    void reset();
};
} // namespace graft
