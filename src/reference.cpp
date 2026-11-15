#include "graft/stl/reference.hpp"
#include "graft/stl/detail/metadata_io.hpp"
namespace stl {
bool ReferenceIndex::close_schur(U id, detail::RunWork &work) {
    auto &n = nodes[id];
    auto &w = work.layers[index.cut_depth[id]];
    U k = n.width(), b = n.boundary.size(), s = n.bag.size();
    std::vector<U> next(O(k) * k, INF);
    for (U i = 0; i < k; ++i)
        next[O(i) * k + i] = 0;
    ++w.up_dirty_nodes;
    w.up_matrix_entries_recomputed += next.size();
    w.up_local_roads += n.roads.size();
    for (auto e : n.roads) {
        U weight = metric.roads[e.id].w;
        next[O(e.a) * k + e.b] = std::min(next[O(e.a) * k + e.b], weight);
        next[O(e.b) * k + e.a] = std::min(next[O(e.b) * k + e.a], weight);
    }
    for (auto &map : n.child_maps) {
        auto &child = nodes[map.child];
        U count = map.position.size(), width = child.width();
        w.up_child_BB_entries_merged += O(count) * count;
        for (U a = 0; a < count; ++a)
            for (U c = 0; c < count; ++c) {
                U value = child.matrix[O(a) * width + c];
                w.up_child_BB_finite_entries += value < INF;
                U &target = next[O(map.position[a]) * k + map.position[c]];
                target = std::min(target, value);
            }
    }
    std::vector<U> C(O(s) * s), E(O(b) * s), cross(O(b) * s, INF), triangle(O(s) * (s + 1) / 2);
    for (U i = 0; i < s; ++i)
        for (U j = 0; j < s; ++j)
            C[O(i) * s + j] = next[O(b + i) * k + b + j];
    for (U i = 0; i < b; ++i)
        for (U j = 0; j < s; ++j)
            E[O(i) * s + j] = next[O(i) * k + b + j];
    for (U i = s; i-- > 0;) {
        O start = O(i) * (2 * O(s) - i + 1) / 2;
        for (U j = i; j < s; ++j)
            triangle[start + j - i] = C[O(i) * s + j];
        for (U a = 0; a < s; ++a) {
            U left = C[O(a) * s + i];
            if (left >= INF)
                continue;
            w.closure_min_plus_executed += s;
            for (U c = 0; c < s; ++c)
                C[O(a) * s + c] = std::min(C[O(a) * s + c], plus(left, C[O(i) * s + c]));
        }
    }
    for (U a = 0; a < b; ++a)
        for (U c = 0; c < s; ++c)
            for (U p = 0; p < s; ++p)
                cross[O(a) * s + c] =
                    std::min(cross[O(a) * s + c], plus(E[O(a) * s + p], C[O(p) * s + c]));
    for (U a = 0; a < b; ++a)
        for (U c = 0; c < b; ++c) {
            U &value = next[O(a) * k + c];
            for (U p = 0; p < s; ++p)
                value = std::min(value, plus(cross[O(a) * s + p], E[O(c) * s + p]));
        }
    for (U a = 0; a < b; ++a)
        for (U c = 0; c < s; ++c)
            next[O(a) * k + b + c] = next[O(b + c) * k + a] = cross[O(a) * s + c];
    for (U a = 0; a < s; ++a)
        for (U c = 0; c < s; ++c) {
            U i = std::min(a, c), j = std::max(a, c);
            next[O(b + a) * k + b + c] = triangle[O(i) * (2 * O(s) - i + 1) / 2 + j - i];
        }
    ss_ops += O(s) * s * s;
    bs_ops += O(b) * s * s;
    bb_ops += O(b) * b * s;
    w.closure_pivots += s;
    w.closure_min_plus_nominal += O(s) * s * s + O(b) * s * s + O(b) * b * s;
    w.closure_min_plus_executed += O(b) * s * s + O(b) * b * s;
    O changed = 0, bb = 0;
    for (U a = 0; a < k; ++a)
        for (U c = 0; c < k; ++c)
            if (next[O(a) * k + c] != n.matrix[O(a) * k + c]) {
                ++changed;
                if (a < b && c < b)
                    ++bb;
                else if (a >= b && c >= b)
                    ++w.up_bag_suffix_entries_changed;
                else
                    ++w.up_cross_entries_changed;
            }
    w.up_matrix_entries_changed += changed;
    w.up_boundary_entries_changed += bb;
    w.up_summary_changed_nodes += changed > 0;
    w.up_boundary_changed_nodes += bb > 0;
    n.matrix.swap(next);
    return changed > 0;
}
ReferenceIndex::ReferenceIndex(const IndexData &data, ReferenceClosure closure)
    : detail::Hierarchy(data.core), data_(data), original_metric_(data.graph),
      original_lookup_(data.graph), closure_(closure) {
    rebuild();
}
void ReferenceIndex::rebuild() {
    detail::RunWork work(levels);
    for (U id = nodes.size(); id-- > 0;)
        if (closure_ == ReferenceClosure::Schur)
            close_schur(id, work);
        else
            close(id, work);
    labels.assign(index.offsets.back(), INF);
    for (const auto &node : nodes) {
        U width = node.width(), boundary = node.boundary.size();
        for (U position = 0; position < node.bag.size(); ++position) {
            U vertex = node.bag[position];
            U *output = labels.data() + index.offsets[vertex];
            for (U at = 0; at < boundary; ++at) {
                U outside = node.boundary[at], count = std::min(node.prefix, index.length[outside]);
                U cost = node.matrix[O(at) * width + boundary + position];
                if (cost >= INF)
                    continue;
                const U *input = labels.data() + index.offsets[outside];
                for (U column = 0; column < count; ++column)
                    output[column] = std::min(output[column], plus(input[column], cost));
            }
            for (U column = 0; column <= position; ++column)
                output[node.prefix + column] =
                    node.matrix[O(boundary + column) * width + boundary + position];
        }
    }
    forest_distance_ = index_detail::forest_distances(data_, original_metric_);
}
void ReferenceIndex::update(const std::vector<RoadUpdate> &batch) {
    auto changes = original_lookup_.normalize(original_metric_, batch);
    for (auto change : changes) {
        U target = data_.road_target[change.road];
        if (target < metric.roads.size())
            metric.set({target, metric.roads[target].w, change.new_w});
        original_metric_.set(change);
    }
    rebuild();
}
Weight ReferenceIndex::query(VertexId source, VertexId target) const {
    return data_.query_with(
        source, target,
        [&](U vertex) -> std::int64_t {
            return vertex < data_.core.graph.n ? 0 : forest_distance_[vertex - data_.core.graph.n];
        },
        [&](U a, U b) { return index.query(labels, a, b); });
}
std::vector<Weight> ReferenceIndex::query(const std::vector<Query> &batch) const {
    std::vector<Weight> result;
    result.reserve(batch.size());
    for (auto query_pair : batch)
        result.push_back(query(query_pair.s, query_pair.t));
    return result;
}
const std::vector<Weight> &ReferenceIndex::values() const {
    return labels;
}
std::vector<Weight> ReferenceIndex::matrices() const {
    std::vector<Weight> result;
    for (const auto &node : nodes)
        result.insert(result.end(), node.matrix.begin(), node.matrix.end());
    return result;
}
} // namespace stl
