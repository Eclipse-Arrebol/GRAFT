#pragma once
#include "graft/maintenance.hpp"
#include <numeric>
namespace graft::detail {
#define WORK_FIELDS(F)                                                                             \
    F(up_dirty_nodes)                                                                              \
    F(up_summary_changed_nodes) F(up_boundary_changed_nodes) F(up_matrix_entries_recomputed)       \
        F(up_matrix_entries_changed) F(up_boundary_entries_changed) F(up_cross_entries_changed)    \
            F(up_bag_suffix_entries_changed) F(up_local_roads) F(up_child_BB_entries_merged)       \
                F(up_child_BB_finite_entries) F(closure_pivots) F(closure_min_plus_nominal)        \
                    F(closure_min_plus_executed) F(down_dirty_nodes) F(down_M_changed_nodes)       \
                        F(down_boundary_changed_nodes) F(down_shared_columns) F(down_shared_due_M) \
                            F(down_shared_due_boundary) F(down_shared_both)                        \
                                F(down_shared_min_plus_nominal) F(down_shared_min_plus_executed)   \
                                    F(down_ancestor_slots_recomputed) F(down_bag_slots_recomputed) \
                                        F(down_labels_changed) F(down_boundary_notifications)      \
                                            F(down_new_column_marks)
struct Layer {
#define DECLARE(name) O name = 0;
    WORK_FIELDS(DECLARE)
#undef DECLARE
    void add(const Layer &other) {
#define ADD(name) name += other.name;
        WORK_FIELDS(ADD)
#undef ADD
    }
};
struct RunWork {
    std::vector<Layer> layers;
    double up_us = 0, down_us = 0, normalize_us = 0;
    explicit RunWork(U n) : layers(n) {}
    Layer total() const {
        Layer result;
        for (auto &w : layers)
            result.add(w);
        return result;
    }
};
struct LocalRoad {
    U id, a, b;
};
struct ChildMap {
    U child;
    std::vector<U> position;
};
struct Node {
    std::vector<U> bag, boundary, children;
    std::vector<LocalRoad> roads;
    std::vector<ChildMap> child_maps;
    std::vector<U> matrix;
    U prefix = 0;
    U width() const {
        return bag.size() + boundary.size();
    }
};
struct Hierarchy {
    const Index &index;
    Graph metric;
    RoadLookup lookup;
    std::vector<Node> nodes;
    std::vector<U> tin, tout, road_owner, labels;
    std::vector<std::vector<U>> consumers;
    std::vector<O> column_offsets;
    U levels = 0;
    O ancestor_violations = 0, boundary_witness_violations = 0;
    explicit Hierarchy(const Index &x)
        : index(x), metric(x.graph), lookup(metric), nodes(x.cut_parent.size()),
          consumers(x.graph.n) {
        U k = nodes.size();
        need(k > 0, "empty cut tree");
        for (U b = 1; b < k; ++b) {
            need(x.cut_parent[b] < b, "parent order");
            nodes[x.cut_parent[b]].children.push_back(b);
        }
        for (U v = 0; v < metric.n; ++v)
            nodes[x.owner[v]].bag.push_back(v);
        tin.resize(k);
        tout.resize(k);
        U clock = 0;
        std::vector<std::pair<U, bool>> stack{{0, false}};
        while (!stack.empty()) {
            auto [b, exit] = stack.back();
            stack.pop_back();
            if (exit) {
                tout[b] = clock;
                continue;
            }
            tin[b] = clock++;
            stack.push_back({b, true});
            for (auto it = nodes[b].children.rbegin(); it != nodes[b].children.rend(); ++it)
                stack.push_back({*it, false});
        }
        need(clock == k, "tree coverage");
        // Both endpoints are on one ancestor chain. Assigning an edge to the
        // deeper bag puts one endpoint in the bag and the other in its interface.
        road_owner.resize(metric.roads.size());
        for (U id = 0; id < metric.roads.size(); ++id) {
            auto e = metric.roads[id];
            U a = x.owner[e.u], b = x.owner[e.v], outside = e.u;
            if (x.cut_depth[a] > x.cut_depth[b]) {
                std::swap(a, b);
                outside = e.v;
            }
            need(ancestor(a, b), "road crosses siblings");
            road_owner[id] = b;
            nodes[b].roads.push_back({id, e.u, e.v});
            for (U p = b; p != a; p = x.cut_parent[p])
                nodes[p].boundary.push_back(outside);
        }
        auto by_length = [&](U a, U c) { return x.length[a] < x.length[c]; };
        for (auto &n : nodes) {
            std::sort(n.bag.begin(), n.bag.end(), by_length);
            std::sort(n.boundary.begin(), n.boundary.end(), by_length);
            n.boundary.erase(std::unique(n.boundary.begin(), n.boundary.end()), n.boundary.end());
        }
        column_offsets.push_back(0);
        for (U b = 0; b < k; ++b) {
            auto &n = nodes[b];
            levels = std::max(levels, x.cut_depth[b] + 1);
            n.prefix = b ? x.cut_end[x.cut_parent[b]] : 0;
            for (U v : n.boundary) {
                ancestor_violations +=
                    !ancestor(x.owner[v], b) || x.owner[v] == b || x.length[v] > n.prefix;
                bool witness = false;
                for (O e = metric.offsets[v]; e < metric.offsets[v + 1]; ++e)
                    witness |= ancestor(b, x.owner[metric.to[e]]);
                boundary_witness_violations += !witness;
                consumers[v].push_back(b);
            }
            for (U j = 0; j < n.bag.size(); ++j)
                need(x.length[n.bag[j]] == n.prefix + j + 1, "bag suffix order");
            std::vector<U> position(x.cut_end[b], NONE);
            for (U j = 0; j < n.boundary.size(); ++j)
                position[x.length[n.boundary[j]] - 1] = j;
            for (U j = 0; j < n.bag.size(); ++j)
                position[x.length[n.bag[j]] - 1] = n.boundary.size() + j;
            for (auto &e : n.roads) {
                e.a = position[x.length[e.a] - 1];
                e.b = position[x.length[e.b] - 1];
                need(e.a != NONE && e.b != NONE, "local road interface");
            }
            for (U c : n.children) {
                ChildMap map;
                map.child = c;
                for (U v : nodes[c].boundary) {
                    U at = position[x.length[v] - 1];
                    need(at != NONE, "child boundary absent from parent interface");
                    map.position.push_back(at);
                }
                n.child_maps.push_back(std::move(map));
            }
            n.matrix.assign(O(n.width()) * n.width(), INF);
            column_offsets.push_back(column_offsets.back() + n.prefix);
        }
        need(ancestor_violations == 0 && boundary_witness_violations == 0, "boundary violations");
        labels.assign(x.distance.size(), INF);
    }
    bool ancestor(U a, U b) const {
        return tin[a] <= tin[b] && tin[b] < tout[a];
    }
    bool close(U id, RunWork &work) {
        auto &n = nodes[id];
        auto &w = work.layers[index.cut_depth[id]];
        U k = n.width(), b = n.boundary.size(), s = n.bag.size();
        std::vector<U> next(O(k) * k, INF), triangle(O(s) * (s + 1) / 2);
        for (U i = 0; i < k; ++i)
            next[O(i) * k + i] = 0;
        ++w.up_dirty_nodes;
        w.up_matrix_entries_recomputed += next.size();
        w.up_local_roads += n.roads.size();
        for (auto road : n.roads) {
            U weight = metric.roads[road.id].w;
            next[O(road.a) * k + road.b] = std::min(next[O(road.a) * k + road.b], weight);
            next[O(road.b) * k + road.a] = std::min(next[O(road.b) * k + road.a], weight);
        }
        for (auto &map : n.child_maps) {
            const auto &child = nodes[map.child];
            U count = map.position.size(), width = child.width();
            w.up_child_BB_entries_merged += O(count) * count;
            for (U i = 0; i < count; ++i) {
                U *row = next.data() + O(map.position[i]) * k;
                for (U j = 0; j < count; ++j) {
                    U value = child.matrix[O(i) * width + j];
                    w.up_child_BB_finite_entries += value < INF;
                    row[map.position[j]] = std::min(row[map.position[j]], value);
                }
            }
        }
        w.closure_pivots += s;
        w.closure_min_plus_nominal += O(s) * k * k;
        for (U i = s; i-- > 0;) {
            U pivot = b + i;
            const U *pivot_row = next.data() + O(pivot) * k;
            O start = O(i) * (2 * O(s) - i + 1) / 2;
            // Capture the suffix-domain row BEFORE allowing earlier bag
            // vertices as intermediates. Boundary vertices are never pivots.
            for (U j = i; j < s; ++j)
                triangle[start + j - i] = pivot_row[b + j];
            for (U a = 0; a < k; ++a) {
                U *row = next.data() + O(a) * k, left = row[pivot];
                if (left >= INF)
                    continue;
                w.closure_min_plus_executed += k;
                for (U c = 0; c < k; ++c)
                    row[c] = std::min(row[c], plus(left, pivot_row[c]));
            }
        }
        for (U i = 0; i < s; ++i) {
            O start = O(i) * (2 * O(s) - i + 1) / 2;
            for (U j = i; j < s; ++j) {
                U value = triangle[start + j - i];
                next[O(b + i) * k + b + j] = next[O(b + j) * k + b + i] = value;
            }
        }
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
};
} // namespace graft::detail
