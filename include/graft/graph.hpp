#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <queue>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace graft {
using U = std::uint32_t;
using O = std::uint64_t;
using VertexId = U;
using Weight = U;
using Offset = O;

constexpr U INF = 0x3fffffffU, NONE = 0xffffffffU;
inline void need(bool ok, const std::string &s) {
    if (!ok)
        throw std::runtime_error(s);
}
inline U plus(U a, U b) {
    return a >= INF || b >= INF || O(a) + b >= INF ? INF : a + b;
}
struct Road {
    U u, v, w, a = 0, b = 0;
};
struct Change {
    U road, old_w, new_w;
};
struct Graph {
    U n = 0;
    std::vector<Road> roads;
    std::vector<O> offsets;
    std::vector<U> to, weight;
    static Graph make(U n, std::vector<Road> roads) {
        need(n > 0, "empty graph");
        Graph g;
        g.n = n;
        g.roads = std::move(roads);
        g.offsets.assign(O(n) + 1, 0);
        for (auto &r : g.roads) {
            need(r.u < n && r.v < n && r.u < r.v && r.w > 0 && r.w < INF, "road");
            ++g.offsets[r.u + 1];
            ++g.offsets[r.v + 1];
        }
        for (U v = 0; v < n; ++v)
            g.offsets[v + 1] += g.offsets[v];
        auto cursor = g.offsets;
        g.to.resize(g.offsets.back());
        g.weight.resize(g.to.size());
        for (auto &r : g.roads) {
            r.a = cursor[r.u]++;
            r.b = cursor[r.v]++;
            g.to[r.a] = r.v;
            g.to[r.b] = r.u;
            g.weight[r.a] = g.weight[r.b] = r.w;
        }
        return g;
    }
    static Graph load(const std::string &name) {
        std::ifstream in(name);
        U n;
        O m;
        need(bool(in >> n >> m), "graph header");
        std::vector<Road> r(m);
        for (auto &e : r)
            need(bool(in >> e.u >> e.v >> e.w), "graph edge");
        return make(n, std::move(r));
    }
    void set(const Change &c) {
        auto &r = roads.at(c.road);
        need(c.new_w > 0 && c.new_w < INF, "positive weight");
        r.w = c.new_w;
        weight[r.a] = weight[r.b] = c.new_w;
    }
};

inline std::vector<U> dijkstra(const Graph &g, U s) {
    std::vector<U> d(g.n, INF);
    using Item = std::pair<U, U>;
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> q;
    d[s] = 0;
    q.push({0, s});
    while (!q.empty()) {
        auto [dv, v] = q.top();
        q.pop();
        if (dv != d[v])
            continue;
        for (O e = g.offsets[v]; e < g.offsets[v + 1]; ++e) {
            U u = g.to[e], value = plus(dv, g.weight[e]);
            if (value < d[u]) {
                d[u] = value;
                q.push({value, u});
            }
        }
    }
    return d;
}

// Read normalized plaintext or DIMACS distance input, optionally gzip-compressed.
// Keep the minimum weight for each undirected road and retain isolated vertices.
Graph load_graph(const std::filesystem::path &input);
void save_graph(const Graph &graph, const std::filesystem::path &output);
} // namespace graft
