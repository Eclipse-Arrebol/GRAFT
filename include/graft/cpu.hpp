#pragma once
#include "graft/maintenance.hpp"
#include <memory>
namespace graft {
enum class CpuAlgorithm { ReferenceLabelSearch, AuthorLabelSearch, AuthorParetoSearch };
CpuAlgorithm default_cpu_algorithm();
const char *algorithm_name(CpuAlgorithm algorithm);

// The immutable hierarchy/index must outlive this mutable metric instance.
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
