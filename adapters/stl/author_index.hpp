#pragma once
#include "graft/index.hpp"
#include <memory>
namespace graft::adapters::stl {
class AuthorIndex {
    struct Impl;
    std::unique_ptr<Impl> impl;

  public:
    explicit AuthorIndex(const Index &index);
    ~AuthorIndex();
    void reset();
    void update(const std::vector<Change> &batch, bool pareto);
    std::vector<U> values() const;
    U query(U source, U target) const;
};
} // namespace graft::adapters::stl
