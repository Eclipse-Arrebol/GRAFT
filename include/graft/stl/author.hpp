#pragma once
#include "graft/stl/index.hpp"
#include <memory>
namespace stl {
class Author {
    struct Impl;
    std::unique_ptr<Impl> impl;

  public:
    explicit Author(const Index &index);
    ~Author();
    void reset();
    void update(const std::vector<Change> &batch, bool pareto);
    std::vector<U> values() const;
    U query(U source, U target) const;
};
} // namespace stl
