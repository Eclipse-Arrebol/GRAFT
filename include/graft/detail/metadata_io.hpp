#pragma once
#include "graft/detail/metadata64.hpp"
#include "graft/detail/partition.hpp"
#include "graft/detail/contraction.hpp"
#include <filesystem>
#include <sstream>
namespace graft::index_detail {
namespace fs = std::filesystem;
inline SeparatorTree read_tree(const fs::path &p) {
    std::ifstream f(p, std::ios::binary);
    char m[8];
    f.read(m, 8);
    need(std::string(m, 8) == "STRCNT01", "tree magic");
    SeparatorTree t;
    read_vec(f, t.owner);
    read_vec(f, t.parent);
    read_vec(f, t.depth);
    read_vec(f, t.path);
    return t;
}
inline void save_tree(const fs::path &p, const SeparatorTree &t) {
    std::ofstream f(p, std::ios::binary);
    f.write("STRCNT01", 8);
    write_vec(f, t.owner);
    write_vec(f, t.parent);
    write_vec(f, t.depth);
    write_vec(f, t.path);
}
inline PrunedIndex assemble(Graph g, const SeparatorTree &t) {
    auto c = contraction_detail::contract(g);
    PrunedIndex x;
    x.graph = std::move(g);
    U n = x.graph.n, core = c.core_to_original.size(), p = n - core;
    x.rank.assign(n, NONE);
    for (U i = 0; i < core; ++i)
        x.rank[c.core_to_original[i]] = i;
    for (U i = 0; i < p; ++i)
        x.rank[c.removed_order[i]] = core + i;
    auto cg = contraction_detail::core_graph(x.graph, c);
    x.core = metadata64(std::move(cg), t);
    x.road_target.assign(x.graph.roads.size(), NONE);
    std::vector<U> parent(p), child_count(p + 1);
    x.root.resize(p);
    x.depth.resize(p);
    x.tin.resize(p);
    x.tout.resize(p);
    x.root_distance.resize(p);
    U road = 0;
    std::vector<U> parent_weight(p);
    for (U id = 0; id < x.graph.roads.size(); ++id) {
        auto e = x.graph.roads[id];
        if (c.parent[e.u] == e.u && c.parent[e.v] == e.v)
            x.road_target[id] = road++;
        else {
            U v = c.parent[e.u] == e.v ? e.u : e.v;
            need(c.parent[v] == (v == e.u ? e.v : e.u), "forest parent road");
            U i = x.rank[v] - core;
            x.road_target[id] = x.core.graph.roads.size() + i;
            parent_weight[i] = e.w;
        }
    }
    need(road == x.core.graph.roads.size(), "core road count");
    for (U i = p; i-- > 0;) {
        U orig = c.removed_order[i], a = x.rank[c.parent[orig]];
        parent[i] = a;
        if (a < core) {
            x.root[i] = a;
            x.depth[i] = 1;
            x.root_distance[i] = parent_weight[i];
        } else {
            U j = a - core;
            need(j > i, "forest deletion order");
            x.root[i] = x.root[j];
            x.depth[i] = x.depth[j] + 1;
            x.root_distance[i] = x.root_distance[j] + parent_weight[i];
            ++child_count[j + 1];
        }
    }
    for (U i = 0; i < p; ++i)
        child_count[i + 1] += child_count[i];
    auto cursor = child_count;
    std::vector<U> children(child_count.back());
    for (U i = 0; i < p; ++i)
        if (parent[i] >= core)
            children[cursor[parent[i] - core]++] = i;
    U clock = 0;
    std::vector<std::pair<U, bool>> stack;
    for (U i = 0; i < p; ++i)
        if (parent[i] < core) {
            stack.push_back({i, false});
            while (!stack.empty()) {
                auto [v, exit] = stack.back();
                stack.pop_back();
                if (exit) {
                    x.tout[v] = clock;
                    continue;
                }
                x.tin[v] = clock++;
                stack.push_back({v, true});
                for (U j = child_count[v + 1]; j > child_count[v];)
                    stack.push_back({children[--j], false});
            }
        }
    need(clock == p, "Euler coverage");
    if (p) {
        x.levels = 1;
        while ((O(1) << x.levels) <= *std::max_element(x.depth.begin(), x.depth.end()))
            ++x.levels;
        x.up.resize(O(x.levels) * p);
        std::copy(parent.begin(), parent.end(), x.up.begin());
        for (U l = 1; l < x.levels; ++l)
            for (U i = 0; i < p; ++i) {
                U a = x.up[O(l - 1) * p + i];
                x.up[O(l) * p + i] = a < core ? a : x.up[O(l - 1) * p + a - core];
            }
    }
    x.validate();
    return x;
}
inline void save_metadata(const fs::path &p, const PrunedIndex &x) {
    std::ofstream f(p, std::ios::binary);
    f.write("LGPUMD01", 8);
    f.write((const char *)&x.graph.n, 4);
    write_vec(f, x.graph.roads);
    x.core.write(f);
    write_vec(f, x.rank);
    write_vec(f, x.road_target);
    write_vec(f, x.root);
    write_vec(f, x.depth);
    write_vec(f, x.tin);
    write_vec(f, x.tout);
    write_vec(f, x.up);
    write_vec(f, x.root_distance);
    f.write((const char *)&x.levels, 4);
    need(bool(f), "metadata write");
}
inline PrunedIndex load_metadata(const fs::path &p) {
    std::ifstream f(p, std::ios::binary);
    char magic[8];
    f.read(magic, 8);
    need(std::string(magic, 8) == "LGPUMD01", "metadata magic");
    PrunedIndex x;
    U n;
    f.read((char *)&n, 4);
    std::vector<Road> roads;
    read_vec(f, roads);
    x.graph = Graph::make(n, std::move(roads));
    O m;
    f.read((char *)&m, 8);
    need(m == 0x53544c4750553031ULL, "core metadata magic");
    auto &z = x.core;
    f.read((char *)&z.graph.n, 4);
    read_vec(f, z.graph.roads);
    read_vec(f, z.graph.offsets);
    read_vec(f, z.graph.to);
    read_vec(f, z.graph.weight);
    read_vec(f, z.owner);
    read_vec(f, z.cut_parent);
    read_vec(f, z.cut_depth);
    read_vec(f, z.cut_end);
    read_vec(f, z.cut_path);
    read_vec(f, z.length);
    read_vec(f, z.parent);
    read_vec(f, z.offsets);
    read_vec(f, z.word_offsets);
    read_vec(f, z.segment_offsets);
    read_vec(f, z.segment_ends);
    read_vec(f, z.distance);
    z.max_length = *std::max_element(z.length.begin(), z.length.end());
    read_vec(f, x.rank);
    read_vec(f, x.road_target);
    read_vec(f, x.root);
    read_vec(f, x.depth);
    read_vec(f, x.tin);
    read_vec(f, x.tout);
    read_vec(f, x.up);
    read_vec(f, x.root_distance);
    f.read((char *)&x.levels, 4);
    need(bool(f), "metadata complete");
    x.validate();
    return x;
}
struct Case {
    std::string name;
    std::vector<RoadUpdate> raw, restore;
};
inline std::vector<Case> cases(const fs::path &p) {
    std::ifstream f(p);
    U n;
    need(bool(f >> n), "cases count");
    std::vector<Case> out(n);
    for (auto &c : out) {
        U count;
        need(bool(f >> c.name >> count), "case header");
        for (U i = 0; i < count; ++i) {
            U a, b, w, old;
            need(bool(f >> a >> b >> w >> old), "case row");
            c.raw.push_back({a, b, w});
            c.restore.push_back({a, b, old});
        }
    }
    return out;
}
inline std::vector<Query> queries(const fs::path &p) {
    std::ifstream f(p, std::ios::binary);
    std::vector<Query> q;
    read_vec(f, q);
    return q;
}
inline U original_dijkstra(const Graph &g, U s, U target) {
    if (s == target)
        return 0;
    std::vector<U> d(g.n, INF);
    using Item = std::pair<U, U>;
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> heap;
    heap.push({0, s});
    d[s] = 0;
    while (!heap.empty()) {
        auto [w, v] = heap.top();
        heap.pop();
        if (w != d[v])
            continue;
        if (v == target)
            return w;
        for (O at = g.offsets[v]; at < g.offsets[v + 1]; ++at) {
            U to = g.to[at], nw = plus(w, g.weight[at]);
            if (nw < d[to]) {
                d[to] = nw;
                heap.push({nw, to});
            }
        }
    }
    return INF;
}
inline std::vector<std::int64_t> forest_distances(const PrunedIndex &x, const Graph &metric) {
    U core = x.core.graph.n, p = x.peeled_count();
    std::vector<U> w(p);
    for (U id = 0; id < metric.roads.size(); ++id)
        if (x.road_target[id] >= x.core.graph.roads.size())
            w[x.road_target[id] - x.core.graph.roads.size()] = metric.roads[id].w;
    std::vector<std::int64_t> d(p);
    for (U i = p; i-- > 0;) {
        U a = x.up[i];
        d[i] = (a < core ? 0 : d[a - core]) + w[i];
    }
    return d;
}
} // namespace graft::index_detail
