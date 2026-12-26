#pragma once
#include "graft/cpu.hpp"
#include "graft/index.hpp"

namespace graft {

// Original vertex/road IDs remain the public interface. Only the
// retained core has tree-label rows; removed degree-one vertices use a forest and LCA.
struct PrunedIndex {
    Graph graph;
    Index core;
    // Dense IDs [0, core.n) are core vertices, remaining IDs index the forest.
    std::vector<U> rank, road_target;
    // Forest-only arrays. up[level * peeled_count + vertex] stores a dense ID.
    std::vector<U> root, depth, tin, tout, up;
    std::vector<O> root_distance;
    U levels = 0;
    U peeled_count() const {
        return root.size();
    }
    U attachment(U dense) const {
        return dense < core.graph.n ? dense : root[dense - core.graph.n];
    }
    U ancestor(U dense, U level) const {
        return dense < core.graph.n ? dense : up[O(level) * peeled_count() + dense - core.graph.n];
    }
    U lca(U a, U b) const;
    template <class ForestDistance, class CoreQuery>
    U query_with(U s, U t, const ForestDistance &forest_distance,
                 const CoreQuery &core_query) const {
        need(s < graph.n && t < graph.n, "invalid query vertex");
        if (s == t)
            return 0;
        U a = rank[s], b = rank[t], ra = attachment(a), rb = attachment(b);
        auto ds = forest_distance(a), dt = forest_distance(b);
        if (ra == rb) {
            auto distance = ds + dt - 2 * forest_distance(lca(a, b));
            return distance >= INF ? INF : U(distance);
        }
        if (ra >= core.graph.n || rb >= core.graph.n)
            return INF;
        U middle = core_query(ra, rb);
        if (middle >= INF || ds >= INF || dt >= INF)
            return INF;
        return plus(plus(U(ds), middle), U(dt));
    }
    U query(U s, U t) const {
        return query_with(
            s, t,
            [&](U v) -> std::int64_t {
                return v < core.graph.n ? 0 : root_distance[v - core.graph.n];
            },
            [&](U a, U b) { return core.query(core.distance, a, b); });
    }
    Graph core_metric(const Graph &metric) const;
    std::vector<U> rebuild_core(const Graph &metric) const;
    void validate() const;
    void write(const std::string &file) const;
    static PrunedIndex read(const std::string &file);
};

// The immutable original/core index and forest topology must outlive the engine.
class PrunedCpuIndex {
    struct Impl;
    std::unique_ptr<Impl> impl_;

  public:
    explicit PrunedCpuIndex(const PrunedIndex &index,
                            CpuAlgorithm algorithm = default_cpu_algorithm());
    ~PrunedCpuIndex();
    PrunedCpuIndex(PrunedCpuIndex &&) noexcept;
    PrunedCpuIndex &operator=(PrunedCpuIndex &&) noexcept;
    UpdateResult update(const std::vector<RoadUpdate> &updates);
    U query(U source, U target) const;
    std::vector<U> query_batch(const std::vector<Query> &queries) const;
    // Core-only tree-label rows. Peeled vertices have no materialized ancestor rows.
    std::vector<U> core_values() const;
    void reset();
};
} // namespace graft
