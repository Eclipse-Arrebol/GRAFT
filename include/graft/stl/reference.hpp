#pragma once
#include "graft/stl/index_data.hpp"
#include "graft/stl/detail/hierarchy.hpp"
namespace stl {
enum class ReferenceClosure { Schur, Floyd };
// Test oracle: rebuild all summaries and labels after each batch. Not a timed
// production update implementation. The metadata must outlive this object.
class ReferenceIndex : private detail::Hierarchy {
    const IndexData &data_;
    Graph original_metric_;
    RoadLookup original_lookup_;
    std::vector<std::int64_t> forest_distance_;
    ReferenceClosure closure_;
    O ss_ops = 0, bs_ops = 0, bb_ops = 0;
    bool close_schur(U id, detail::RunWork &work);
    void rebuild();

  public:
    explicit ReferenceIndex(const IndexData &data,
                            ReferenceClosure closure = ReferenceClosure::Schur);
    void update(const std::vector<RoadUpdate> &batch);
    Weight query(VertexId source, VertexId target) const;
    std::vector<Weight> query(const std::vector<Query> &batch) const;
    const std::vector<Weight> &values() const;
    std::vector<Weight> matrices() const;
};
} // namespace stl
