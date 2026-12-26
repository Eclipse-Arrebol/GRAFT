#include "graft/peeled_index.hpp"
#include <numeric>

namespace graft {
namespace {
constexpr O PRUNED_MAGIC = 0x53544c5052553031ULL, LEGACY_MAGIC = 0x53544c4750553031ULL;
struct Fenwick {
    std::vector<std::int64_t> tree;
    explicit Fenwick(U n) : tree(O(n) + 1, 0) {}
    void add(U at, std::int64_t delta) {
        for (O i = O(at) + 1; i < tree.size(); i += i & -i)
            tree[i] += delta;
    }
    void range_add(U begin, U end, std::int64_t delta) {
        add(begin, delta);
        if (O(end) + 1 < tree.size())
            add(end, -delta);
    }
    std::int64_t point(U at) const {
        std::int64_t sum = 0;
        for (O i = O(at) + 1; i; i -= i & -i)
            sum += tree[i];
        return sum;
    }
};
} // namespace
U PrunedIndex::lca(U a, U b) const {
    auto d = [&](U v) { return v < core.graph.n ? 0 : depth[v - core.graph.n]; };
    if (d(a) < d(b))
        std::swap(a, b);
    U diff = d(a) - d(b);
    for (U level = 0; diff; ++level, diff >>= 1)
        if (diff & 1)
            a = ancestor(a, level);
    if (a == b)
        return a;
    for (U level = levels; level-- > 0;) {
        U aa = ancestor(a, level), bb = ancestor(b, level);
        if (aa != bb) {
            a = aa;
            b = bb;
        }
    }
    return ancestor(a, 0);
}
Graph PrunedIndex::core_metric(const Graph &metric) const {
    need(metric.n == graph.n && metric.roads.size() == graph.roads.size(), "metric dimensions");
    auto g = core.graph;
    for (U id = 0; id < metric.roads.size(); ++id)
        if (road_target[id] < g.roads.size()) {
            U target = road_target[id];
            g.set({target, g.roads[target].w, metric.roads[id].w});
        }
    return g;
}
std::vector<U> PrunedIndex::rebuild_core(const Graph &metric) const {
    return core.graph.n ? core.rebuild(core_metric(metric)) : std::vector<U>{};
}
void PrunedIndex::validate() const {
    U c = core.graph.n, p = peeled_count(), n = graph.n;
    need(n > 0 && O(c) + p == n && rank.size() == n && road_target.size() == graph.roads.size(),
         "pruned dimensions");
    need(depth.size() == p && tin.size() == p && tout.size() == p && root_distance.size() == p &&
             levels <= 32 && up.size() == O(levels) * p && (p ? levels > 0 : levels == 0),
         "forest dimensions");
    std::vector<uint8_t> seen(n), order(p);
    for (U v : rank) {
        need(v < n && !seen[v], "vertex mapping");
        seen[v] = 1;
    }
    for (U i = 0; i < p; ++i) {
        need(root[i] < n && tin[i] < tout[i] && tout[i] <= p && !order[tin[i]], "forest interval");
        order[tin[i]] = 1;
        U a = up[i];
        need(a < n, "forest parent");
        if (a == c + i)
            need(root[i] == a && depth[i] == 0 && root_distance[i] == 0, "forest component root");
        else if (a < c)
            need(root[i] == a && depth[i] == 1, "core attachment");
        else {
            U j = a - c;
            need(depth[j] < NONE && depth[i] == depth[j] + 1 && root[i] == root[j] &&
                     tin[j] < tin[i] && tout[i] <= tout[j],
                 "forest ancestry");
        }
        need((O(1) << levels) > depth[i], "forest lifting coverage");
        for (U level = 1; level < levels; ++level) {
            U prev = up[O(level - 1) * p + i];
            need(prev < n, "lifting vertex");
            need(up[O(level) * p + i] == (prev < c ? prev : up[O(level - 1) * p + prev - c]),
                 "lifting relation");
        }
    }
    std::vector<uint8_t> core_edges(core.graph.roads.size()), tree_edges(p);
    for (U id = 0; id < graph.roads.size(); ++id) {
        auto edge = graph.roads[id];
        U a = rank[edge.u], b = rank[edge.v], target = road_target[id];
        if (target < core.graph.roads.size()) {
            const auto &e = core.graph.roads[target];
            need(!core_edges[target] && a == e.u && b == e.v && edge.w == e.w, "core road mapping");
            core_edges[target] = 1;
        } else {
            O child = O(target) - core.graph.roads.size();
            need(child < p, "forest road mapping");
            U v = c + child, parent = up[child];
            need(!tree_edges[child] && parent != v &&
                     ((a == v && b == parent) || (b == v && a == parent)),
                 "forest road endpoints");
            O base = parent < c ? 0 : root_distance[parent - c];
            need(root_distance[child] == base + edge.w, "forest root distance");
            tree_edges[child] = 1;
        }
    }
    for (auto used : core_edges)
        need(used, "missing core road");
    for (U i = 0; i < p; ++i)
        need(bool(tree_edges[i]) == (up[i] != c + i), "missing forest road");
}
void PrunedIndex::write(const std::string &file) const {
    std::ofstream out(file, std::ios::binary);
    O magic = PRUNED_MAGIC;
    out.write((const char *)&magic, 8);
    out.write((const char *)&graph.n, 4);
    write_vec(out, graph.roads);
    U c = core.graph.n;
    out.write((const char *)&c, 4);
    if (c)
        core.write(out);
    write_vec(out, rank);
    write_vec(out, road_target);
    write_vec(out, root);
    write_vec(out, depth);
    write_vec(out, tin);
    write_vec(out, tout);
    write_vec(out, up);
    write_vec(out, root_distance);
    out.write((const char *)&levels, 4);
    need(bool(out), "pruned cache write");
}
PrunedIndex PrunedIndex::read(const std::string &file) {
    std::ifstream in(file, std::ios::binary);
    O magic = 0;
    in.read((char *)&magic, 8);
    PrunedIndex x;
    if (magic == LEGACY_MAGIC) {
        in.seekg(0);
        x.core = Index::read(in);
        x.graph = x.core.graph;
        x.rank.resize(x.graph.n);
        std::iota(x.rank.begin(), x.rank.end(), 0);
        x.road_target.resize(x.graph.roads.size());
        std::iota(x.road_target.begin(), x.road_target.end(), 0);
    } else {
        need(magic == PRUNED_MAGIC, "unrecognized peeled-index cache format");
        U n = 0, c = 0;
        in.read((char *)&n, 4);
        std::vector<Road> roads;
        read_vec(in, roads);
        x.graph = Graph::make(n, std::move(roads));
        in.read((char *)&c, 4);
        if (c) {
            x.core = Index::read(in);
            need(x.core.graph.n == c, "cached core dimensions");
        }
        read_vec(in, x.rank);
        read_vec(in, x.road_target);
        read_vec(in, x.root);
        read_vec(in, x.depth);
        read_vec(in, x.tin);
        read_vec(in, x.tout);
        read_vec(in, x.up);
        read_vec(in, x.root_distance);
        in.read((char *)&x.levels, 4);
        need(bool(in), "truncated pruned cache");
    }
    x.validate();
    return x;
}
struct PrunedCpuIndex::Impl {
    const PrunedIndex &index;
    Graph metric;
    RoadLookup lookup;
    Fenwick delta;
    std::unique_ptr<CpuIndex> core;
    Impl(const PrunedIndex &i, CpuAlgorithm algorithm)
        : index(i), metric(i.graph), lookup(i.graph), delta(i.peeled_count()) {
        if (i.core.graph.n)
            core = std::make_unique<CpuIndex>(i.core, algorithm);
    }
    std::int64_t forest_distance(U v) const {
        if (v < index.core.graph.n)
            return 0;
        U i = v - index.core.graph.n;
        return std::int64_t(index.root_distance[i]) + delta.point(index.tin[i]);
    }
};
PrunedCpuIndex::PrunedCpuIndex(const PrunedIndex &i, CpuAlgorithm algorithm)
    : impl_(std::make_unique<Impl>(i, algorithm)) {}
PrunedCpuIndex::~PrunedCpuIndex() = default;
PrunedCpuIndex::PrunedCpuIndex(PrunedCpuIndex &&) noexcept = default;
PrunedCpuIndex &PrunedCpuIndex::operator=(PrunedCpuIndex &&) noexcept = default;
UpdateResult PrunedCpuIndex::update(const std::vector<RoadUpdate> &raw) {
    auto &p = *impl_;
    auto changes = p.lookup.normalize(p.metric, raw);
    if (changes.empty())
        return {};
    std::vector<RoadUpdate> core_updates;
    for (auto c : changes) {
        U target = p.index.road_target[c.road];
        if (target < p.index.core.graph.roads.size()) {
            auto r = p.index.core.graph.roads[target];
            core_updates.push_back({r.u, r.v, c.new_w});
        }
    }
    if (!core_updates.empty())
        p.core->update(core_updates);
    for (auto c : changes) {
        U target = p.index.road_target[c.road];
        if (target >= p.index.core.graph.roads.size()) {
            U i = target - p.index.core.graph.roads.size();
            p.delta.range_add(p.index.tin[i], p.index.tout[i], std::int64_t(c.new_w) - c.old_w);
        }
        p.metric.set(c);
    }
    return {changes.size()};
}
U PrunedCpuIndex::query(U s, U t) const {
    const auto &p = *impl_;
    return p.index.query_with(
        s, t, [&](U v) { return p.forest_distance(v); },
        [&](U a, U b) { return p.core->query(a, b); });
}
std::vector<U> PrunedCpuIndex::query_batch(const std::vector<Query> &queries) const {
    std::vector<U> out;
    out.reserve(queries.size());
    for (auto q : queries)
        out.push_back(query(q.s, q.t));
    return out;
}
std::vector<U> PrunedCpuIndex::core_values() const {
    return impl_->core ? impl_->core->values() : std::vector<U>{};
}
void PrunedCpuIndex::reset() {
    auto &p = *impl_;
    p.metric = p.index.graph;
    std::fill(p.delta.tree.begin(), p.delta.tree.end(), 0);
    if (p.core)
        p.core->reset();
}
} // namespace graft
