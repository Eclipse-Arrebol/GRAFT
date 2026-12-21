#pragma once
#include "graft/index.hpp"
#include <numeric>
namespace graft::contraction_detail {
struct Contraction {
    std::vector<U> parent, edge_weight, root_original, root_compact, offset, core_to_original,
        round, removed_order;
    O removed_roads = 0, rounds = 0, max_offset = 0;
};
inline Contraction contract(const Graph &g) {
    Contraction c;
    U n = g.n;
    c.parent.resize(n);
    std::iota(c.parent.begin(), c.parent.end(), 0);
    c.edge_weight.assign(n, 0);
    c.round.assign(n, 0);
    std::vector<U> degree(n), current(n);
    std::vector<uint8_t> live(n, 1), scheduled(n);
    std::iota(current.begin(), current.end(), 0);
    for (U v = 0; v < n; ++v)
        degree[v] = g.offsets[v + 1] - g.offsets[v];
    U iteration = 0;
    while (!current.empty()) {
        std::vector<U> removed, neighbors;
        for (U v : current)
            if (live[v] && degree[v] == 1 && !scheduled[v]) {
                U parent = NONE, weight = 0;
                for (O at = g.offsets[v]; at < g.offsets[v + 1]; ++at)
                    if (live[g.to[at]]) {
                        need(parent == NONE, "single live neighbor");
                        parent = g.to[at];
                        weight = g.weight[at];
                    }
                need(parent != NONE, "degree and live neighbors");
                // A two-vertex live component must keep its final road and both anchors.
                if (degree[parent] != 1) {
                    scheduled[v] = 1;
                    removed.push_back(v);
                    neighbors.push_back(parent);
                    c.parent[v] = parent;
                    c.edge_weight[v] = weight;
                }
            }
        if (removed.empty())
            break;
        ++iteration;
        std::sort(removed.begin(), removed.end());
        for (U v : removed) {
            live[v] = 0;
            c.round[v] = iteration;
            c.removed_order.push_back(v);
        }
        for (U v : removed)
            for (O at = g.offsets[v]; at < g.offsets[v + 1]; ++at)
                if (live[g.to[at]]) {
                    need(degree[g.to[at]] > 0, "live degree decrement");
                    --degree[g.to[at]];
                }
        current = std::move(neighbors);
        std::sort(current.begin(), current.end());
        current.erase(std::unique(current.begin(), current.end()), current.end());
    }
    c.rounds = iteration;
    std::vector<U> compact(n, NONE);
    for (U v = 0; v < n; ++v)
        if (live[v]) {
            compact[v] = c.core_to_original.size();
            c.core_to_original.push_back(v);
        }
    c.root_original.resize(n);
    c.root_compact.resize(n);
    c.offset.assign(n, 0);
    for (U v : c.core_to_original) {
        c.root_original[v] = v;
        c.root_compact[v] = compact[v];
        need(c.parent[v] == v, "live parent self");
    }
    for (O at = c.removed_order.size(); at-- > 0;) {
        U v = c.removed_order[at], p = c.parent[v];
        need(live[p] || c.round[p] > c.round[v], "acyclic simultaneous contraction");
        c.root_original[v] = c.root_original[p];
        c.root_compact[v] = c.root_compact[p];
        O offset = O(c.offset[p]) + c.edge_weight[v];
        need(offset <= O(UINT32_MAX), "uint32 contraction offset overflow");
        c.offset[v] = offset;
        c.max_offset = std::max(c.max_offset, offset);
    }
    for (auto &e : g.roads)
        if (!live[e.u] || !live[e.v]) {
            ++c.removed_roads;
            need(c.root_compact[e.u] == c.root_compact[e.v], "pendant road root equality");
        }
    need(c.removed_roads == c.removed_order.size(), "one pendant road per removed vertex");
    need(c.core_to_original.size() + c.removed_order.size() == n, "vertex coverage");
    return c;
}
inline Graph core_graph(const Graph &g, const Contraction &c) {
    std::vector<Road> roads;
    roads.reserve(g.roads.size() - c.removed_roads);
    for (auto &e : g.roads)
        if (c.parent[e.u] == e.u && c.parent[e.v] == e.v)
            roads.push_back({c.root_compact[e.u], c.root_compact[e.v], e.w});
    need(roads.size() + c.removed_roads == g.roads.size(), "road coverage");
    return Graph::make(c.core_to_original.size(), std::move(roads));
}
} // namespace graft::contraction_detail
