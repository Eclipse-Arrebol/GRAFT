#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <queue>
#include <random>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace graft {
using U = std::uint32_t;
using O = std::uint64_t;
constexpr U INF = 0x3fffffffU, NONE = 0xffffffffU;
inline void need(bool ok, const std::string &s) {
    if (!ok)
        throw std::runtime_error(s);
}
inline U plus(U a, U b) {
    return a >= INF || b >= INF || O(a) + b >= INF ? INF : a + b;
}
using Clock = std::chrono::steady_clock;
inline double micros(Clock::time_point t) {
    return std::chrono::duration<double, std::micro>(Clock::now() - t).count();
}
template <class T> void write_vec(std::ostream &out, const std::vector<T> &v) {
    O n = v.size();
    out.write((const char *)&n, 8);
    out.write((const char *)v.data(), n * sizeof(T));
    need(bool(out), "write vector");
}
template <class T> void read_vec(std::istream &in, std::vector<T> &v) {
    O n = 0;
    in.read((char *)&n, 8);
    need(bool(in) && n < (1ULL << 34), "read vector size");
    v.resize(n);
    in.read((char *)v.data(), n * sizeof(T));
    need(bool(in), "read vector");
}
struct Road {
    U u, v, w, a = 0, b = 0;
};
struct Change {
    U road, old_w, new_w;
};
struct Query {
    U s, t;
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
struct CutTree {
    std::vector<U> owner, parent, depth;
    std::vector<O> path;
};
struct Index {
    Graph graph;
    std::vector<U> owner, cut_parent, cut_depth, cut_end, length, parent;
    std::vector<O> cut_path, offsets, word_offsets, segment_offsets;
    std::vector<U> segment_ends, distance;
    U max_length = 0;
    U common(U s, U t) const {
        U a = owner[s], b = owner[t], level = std::min(cut_depth[a], cut_depth[b]);
        O diff = cut_path[a] ^ cut_path[b];
        if (diff)
            level = std::min(level, U(__builtin_ctzll(diff)));
        return std::min({length[s], length[t], segment_ends[segment_offsets[s] + level]});
    }
    U query(const std::vector<U> &d, U s, U t) const {
        if (s == t)
            return 0;
        U count = common(s, t), best = INF;
        for (U j = 0; j < count; ++j)
            best = std::min(best, plus(d[offsets[s] + j], d[offsets[t] + j]));
        return best;
    }
    void finish() {
        offsets.assign(O(graph.n) + 1, 0);
        word_offsets.assign(O(graph.n) + 1, 0);
        max_length = 0;
        for (U v = 0; v < graph.n; ++v) {
            need(length[v] > 0 && length[v] < 32767, "label length");
            offsets[v + 1] = offsets[v] + length[v];
            word_offsets[v + 1] = word_offsets[v] + (length[v] + 31) / 32;
            max_length = std::max(max_length, length[v]);
        }
    }
    static Index from_tree(Graph g, const CutTree &tree) {
        Index x;
        x.graph = std::move(g);
        x.owner = tree.owner;
        x.cut_parent = tree.parent;
        x.cut_depth = tree.depth;
        x.cut_path = tree.path;
        U n = x.graph.n, k = x.cut_parent.size();
        need(n && k && x.owner.size() == n && x.cut_depth.size() == k && x.cut_path.size() == k,
             "cut dimensions");
        std::vector<std::vector<U>> bags(k);
        for (U v = 0; v < n; ++v) {
            need(x.owner[v] < k, "vertex cut");
            bags[x.owner[v]].push_back(v);
        }
        x.cut_end.resize(k);
        x.length.resize(n);
        x.parent.assign(n, NONE);
        std::vector<U> last(k, NONE);
        for (U b = 0; b < k; ++b) {
            need(b == 0 ? x.cut_parent[b] == b : x.cut_parent[b] < b, "cut parent order");
            U p = x.cut_parent[b], base = b == 0 ? 0 : x.cut_end[p],
              previous = b == 0 ? NONE : last[p];
            for (U j = 0; j < bags[b].size(); ++j) {
                U v = bags[b][j];
                x.length[v] = base + j + 1;
                x.parent[v] = previous;
                previous = v;
            }
            last[b] = previous;
            x.cut_end[b] = base + bags[b].size();
        }
        // Verify that every original edge joins comparable cut owners. This is
        // essential: a local column index must identify the same ancestor at
        // both ends whenever both rows contain that column.
        for (auto e : x.graph.roads) {
            U a = x.owner[e.u], b = x.owner[e.v];
            while (x.cut_depth[a] > x.cut_depth[b])
                a = x.cut_parent[a];
            while (x.cut_depth[b] > x.cut_depth[a])
                b = x.cut_parent[b];
            need(a == b, "original edge crosses separator siblings");
        }
        x.segment_offsets.assign(O(n) + 1, 0);
        for (U v = 0; v < n; ++v)
            x.segment_offsets[v + 1] = x.segment_offsets[v] + x.cut_depth[x.owner[v]] + 1;
        x.segment_ends.resize(x.segment_offsets.back());
        for (U v = 0; v < n; ++v) {
            U b = x.owner[v];
            for (;;) {
                x.segment_ends[x.segment_offsets[v] + x.cut_depth[b]] = x.cut_end[b];
                if (b == 0)
                    break;
                b = x.cut_parent[b];
            }
        }
        x.finish();
        return x;
    }
    std::vector<U> rebuild(const Graph &g) const {
        std::vector<U> out(offsets.back(), INF), dist(g.n), stamp(g.n, 0);
        using Item = std::pair<U, U>;
        std::priority_queue<Item, std::vector<Item>, std::greater<Item>> queue;
        for (U root = 0; root < g.n; ++root) {
            U epoch = root + 1, j = length[root] - 1;
            dist[root] = 0;
            stamp[root] = epoch;
            queue.push({0, root});
            while (!queue.empty()) {
                auto [d, v] = queue.top();
                queue.pop();
                if (stamp[v] != epoch || dist[v] != d)
                    continue;
                out[offsets[v] + j] = d;
                for (O e = g.offsets[v]; e < g.offsets[v + 1]; ++e) {
                    U u = g.to[e];
                    if (length[u] <= j)
                        continue;
                    U value = plus(d, g.weight[e]);
                    if (stamp[u] != epoch || value < dist[u]) {
                        dist[u] = value;
                        stamp[u] = epoch;
                        queue.push({value, u});
                    }
                }
            }
        }
        return out;
    }
    void write(std::ostream &out) const {
        O magic = 0x53544c4750553031ULL;
        out.write((char *)&magic, 8);
        out.write((char *)&graph.n, 4);
        write_vec(out, graph.roads);
        write_vec(out, graph.offsets);
        write_vec(out, graph.to);
        write_vec(out, graph.weight);
        write_vec(out, owner);
        write_vec(out, cut_parent);
        write_vec(out, cut_depth);
        write_vec(out, cut_end);
        write_vec(out, cut_path);
        write_vec(out, length);
        write_vec(out, parent);
        write_vec(out, offsets);
        write_vec(out, word_offsets);
        write_vec(out, segment_offsets);
        write_vec(out, segment_ends);
        write_vec(out, distance);
    }
    void write(const std::string &file) const {
        std::ofstream out(file, std::ios::binary);
        write(out);
    }
    static Index read(std::istream &in) {
        O magic = 0;
        Index x;
        in.read((char *)&magic, 8);
        need(magic == 0x53544c4750553031ULL, "unrecognized tree-label index format");
        in.read((char *)&x.graph.n, 4);
        read_vec(in, x.graph.roads);
        read_vec(in, x.graph.offsets);
        read_vec(in, x.graph.to);
        read_vec(in, x.graph.weight);
        read_vec(in, x.owner);
        read_vec(in, x.cut_parent);
        read_vec(in, x.cut_depth);
        read_vec(in, x.cut_end);
        read_vec(in, x.cut_path);
        read_vec(in, x.length);
        read_vec(in, x.parent);
        read_vec(in, x.offsets);
        read_vec(in, x.word_offsets);
        read_vec(in, x.segment_offsets);
        read_vec(in, x.segment_ends);
        read_vec(in, x.distance);
        x.max_length = *std::max_element(x.length.begin(), x.length.end());
        need(x.distance.size() == x.offsets.back(), "tree-label array size mismatch");
        return x;
    }
    static Index read(const std::string &file) {
        std::ifstream in(file, std::ios::binary);
        return read(in);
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
struct Work {
    O invalid = 0, relax = 0, edges = 0, pops = 0;
};
struct LabelSearch {
    const Index &index;
    Graph graph;
    std::vector<U> d, mark;
    std::vector<std::pair<U, U>> affected;
    Work work;
    explicit LabelSearch(const Index &i)
        : index(i), graph(i.graph), d(i.distance), mark(i.word_offsets.back(), 0) {
        affected.reserve(i.distance.size());
    }
    void reset() {
        graph = index.graph;
        d = index.distance;
        std::fill(mark.begin(), mark.end(), 0);
        affected.clear();
        work = {};
    }
    bool has(U v, U j) const {
        return mark[index.word_offsets[v] + j / 32] & (1U << (j % 32));
    }
    template <bool COUNT> bool add(U v, U j) {
        U &word = mark[index.word_offsets[v] + j / 32], bit = 1U << (j % 32);
        if (word & bit)
            return false;
        word |= bit;
        affected.push_back({v, j});
        if constexpr (COUNT)
            ++work.invalid;
        return true;
    }
    template <bool COUNT = false> void update(const std::vector<Change> &batch) {
        work = {};
        affected.clear();
        using Item = std::tuple<U, U, U>;
        std::priority_queue<Item, std::vector<Item>, std::greater<Item>> q;
        for (auto c : batch)
            if (c.new_w > c.old_w) {
                auto r = graph.roads[c.road];
                need(r.w == c.old_w, "CPU old weight");
                for (U j = 0; j < std::min(index.length[r.u], index.length[r.v]); ++j) {
                    U a = d[index.offsets[r.u] + j], b = d[index.offsets[r.v] + j];
                    if (a < INF && plus(a, c.old_w) == b)
                        add<COUNT>(r.v, j);
                    if (b < INF && plus(b, c.old_w) == a)
                        add<COUNT>(r.u, j);
                }
            }
        for (O at = 0; at < affected.size(); ++at) {
            auto [v, j] = affected[at];
            U dv = d[index.offsets[v] + j];
            for (O e = graph.offsets[v]; e < graph.offsets[v + 1]; ++e) {
                if constexpr (COUNT)
                    ++work.edges;
                U u = graph.to[e];
                if (index.length[u] > j && dv < INF &&
                    plus(dv, graph.weight[e]) == d[index.offsets[u] + j])
                    add<COUNT>(u, j);
            }
        }
        for (auto c : batch)
            if (c.new_w > c.old_w)
                graph.set(c);
        for (auto [v, j] : affected)
            d[index.offsets[v] + j] = INF;
        for (auto [v, j] : affected) {
            U best = INF;
            for (O e = graph.offsets[v]; e < graph.offsets[v + 1]; ++e) {
                if constexpr (COUNT)
                    ++work.edges;
                U u = graph.to[e];
                if (index.length[u] > j && !has(u, j))
                    best = std::min(best, plus(d[index.offsets[u] + j], graph.weight[e]));
            }
            if (best < INF) {
                d[index.offsets[v] + j] = best;
                q.push({best, v, j});
            }
        }
        auto search = [&](bool repair) {
            while (!q.empty()) {
                auto [dv, v, j] = q.top();
                q.pop();
                if constexpr (COUNT)
                    ++work.pops;
                if (dv != d[index.offsets[v] + j])
                    continue;
                for (O e = graph.offsets[v]; e < graph.offsets[v + 1]; ++e) {
                    if constexpr (COUNT)
                        ++work.edges;
                    U u = graph.to[e];
                    if (index.length[u] <= j || (repair && !has(u, j)))
                        continue;
                    U value = plus(dv, graph.weight[e]);
                    if (value < d[index.offsets[u] + j]) {
                        d[index.offsets[u] + j] = value;
                        if constexpr (COUNT)
                            ++work.relax;
                        q.push({value, u, j});
                    }
                }
            }
        };
        search(true);
        for (auto [v, j] : affected)
            mark[index.word_offsets[v] + j / 32] = 0;
        for (auto c : batch)
            if (c.new_w < c.old_w) {
                need(graph.roads[c.road].w == c.old_w, "CPU decrease old weight");
                graph.set(c);
            }
        for (auto c : batch)
            if (c.new_w < c.old_w) {
                auto r = graph.roads[c.road];
                for (U j = 0; j < std::min(index.length[r.u], index.length[r.v]); ++j)
                    for (int direction = 0; direction < 2; ++direction) {
                        U a = direction ? r.v : r.u, b = direction ? r.u : r.v,
                          value = plus(d[index.offsets[a] + j], c.new_w);
                        if (value < d[index.offsets[b] + j]) {
                            d[index.offsets[b] + j] = value;
                            if constexpr (COUNT)
                                ++work.relax;
                            q.push({value, b, j});
                        }
                    }
            }
        search(false);
    }
};
inline std::vector<Change> canonical(const Graph &g, const std::vector<std::pair<U, U>> &raw) {
    std::map<U, U> last;
    for (auto [id, w] : raw) {
        need(id < g.roads.size() && w > 0 && w < INF, "canonical update");
        last[id] = w;
    }
    std::vector<Change> out;
    for (auto [id, w] : last)
        if (w != g.roads[id].w)
            out.push_back({id, g.roads[id].w, w});
    return out;
}
} // namespace graft
