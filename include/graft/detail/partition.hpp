#pragma once
// Canonical topology-only point separators. Terminal-touch failures retry four axes.
#include <string>
#include "graft/detail/tree_options.hpp"
#include <cmath>
#include <functional>
#include <numeric>
namespace graft::partition_detail {
struct Edge {
    U to, w = 1;
};
struct Region {
    std::vector<U> ids;
    std::vector<std::vector<Edge>> adj;
};
struct Split {
    std::vector<U> left, right, cut;
    double score = 1e100;
};
struct FlowRecord {
    U n = 0, pinned = 0;
    double fraction = 0;
    int total = 0, large = 0;
    O touching_edges = 0;
    U witness_u = NONE, witness_v = NONE;
    U cut = 0, left = 0, right = 0;
    std::string reason = "not_finished";
};
struct CoverRecord {
    double fraction = 0, score = 0;
    U cut = 0, left = 0, right = 0;
};
struct Trace {
    std::string path = "unknown";
    U components = 0, selected_flow = 0;
    double fraction = -1;
    std::vector<FlowRecord> flows;
    std::vector<CoverRecord> covers;
};
struct RetryRecord {
    U node, depth, n, cut, left, right, selected;
    O touching;
    U witness_u, witness_v;
    std::string path;
};
struct Builder {
    bool fallback_repair = true;
    std::vector<RetryRecord> retries;

    Trace trace;

    double balance;
    U terminal;
    CutOptions options;
    CutBuildStats stats;
    SeparatorTree tree;
    explicit Builder(U n, CutOptions o, bool repair = true)
        : balance(o.balance), terminal(o.leaf_size), options(std::move(o)) {
        tree.owner.assign(n, NONE);
        fallback_repair = repair;
    }
    std::vector<U> bfs(const Region &r, U source) {
        std::vector<U> d(r.ids.size(), UINT32_MAX), q{source};
        d[source] = 0;
        for (O at = 0; at < q.size(); ++at)
            for (auto e : r.adj[q[at]])
                if (d[e.to] == UINT32_MAX) {
                    d[e.to] = d[q[at]] + 1;
                    q.push_back(e.to);
                }
        return d;
    }
    Split cover(const Region &r, const std::vector<uint8_t> &side) {
        U n = r.ids.size();
        std::vector<U> ml(n, UINT32_MAX), mr(n, UINT32_MAX), level(n);
        std::vector<std::vector<U>> cross(n);
        for (U v = 0; v < n; ++v)
            if (!side[v])
                for (auto e : r.adj[v])
                    if (side[e.to])
                        cross[v].push_back(e.to);
        while (true) {
            std::vector<U> q;
            for (U v = 0; v < n; ++v) {
                level[v] = UINT32_MAX;
                if (!side[v] && ml[v] == UINT32_MAX) {
                    level[v] = 0;
                    q.push_back(v);
                }
            }
            bool found = false;
            for (O at = 0; at < q.size(); ++at)
                for (U w : cross[q[at]]) {
                    U u = mr[w];
                    if (u == UINT32_MAX)
                        found = true;
                    else if (level[u] == UINT32_MAX) {
                        level[u] = level[q[at]] + 1;
                        q.push_back(u);
                    }
                }
            if (!found)
                break;
            std::function<bool(U)> augment = [&](U v) {
                for (U w : cross[v]) {
                    U u = mr[w];
                    if (u == UINT32_MAX || (level[u] == level[v] + 1 && augment(u))) {
                        ml[v] = w;
                        mr[w] = v;
                        return true;
                    }
                }
                level[v] = UINT32_MAX;
                return false;
            };
            for (U v = 0; v < n; ++v)
                if (!side[v] && ml[v] == UINT32_MAX)
                    augment(v);
        }
        std::vector<uint8_t> seen(n);
        std::vector<U> q;
        for (U v = 0; v < n; ++v)
            if (!side[v] && ml[v] == UINT32_MAX) {
                seen[v] = 1;
                q.push_back(v);
            }
        for (O at = 0; at < q.size(); ++at) {
            U v = q[at];
            for (U w : cross[v])
                if (ml[v] != w && !seen[w]) {
                    seen[w] = 1;
                    U u = mr[w];
                    if (u != UINT32_MAX && !seen[u]) {
                        seen[u] = 1;
                        q.push_back(u);
                    }
                }
        }
        Split p;
        for (U v = 0; v < n; ++v) {
            bool cut = side[v] ? seen[v] : !seen[v];
            if (cut)
                p.cut.push_back(v);
            else if (side[v])
                p.right.push_back(v);
            else
                p.left.push_back(v);
        }
        double small = double(std::min(p.left.size(), p.right.size())) / n;
        // Favor small cuts; penalize failure to meet the declared balance.
        p.score = p.cut.size() + n * std::max(0., balance - small) * 10.;
        if (p.left.empty() || p.right.empty())
            p.score = 1e99;
        return p;
    }
    Split flow_cut(const Region &r, const std::vector<U> &order, double terminal_fraction) {
        ++stats.flow_calls;
        FlowRecord record;
        record.n = r.ids.size();
        record.fraction = terminal_fraction;

        // Pin two beta-sized terminal sets; minimum vertex cut may move anywhere
        // in the intervening region, unlike a cover of just one crossing frontier.
        struct Arc {
            U to, rev;
            int cap;
        };
        U n = r.ids.size(), source = 2 * n, sink = source + 1, N = sink + 1;
        std::vector<std::vector<Arc>> net(N);
        auto add = [&](U a, U b, int cap) {
            U ar = net[a].size(), br = net[b].size();
            net[a].push_back({b, br, cap});
            net[b].push_back({a, ar, 0});
        };
        U pinned = std::max(U(1), U(n * terminal_fraction));
        std::vector<uint8_t> terminal_side(n, 0);
        for (U i = 0; i < pinned; ++i) {
            terminal_side[order[i]] = 1;
            terminal_side[order[n - 1 - i]] = 2;
        }
        int large = n + 1;
        record.pinned = pinned;
        record.large = large;

        for (U v = 0; v < n; ++v) {
            int cost = 1;
            add(2 * v, 2 * v + 1, terminal_side[v] ? large : cost);
            if (terminal_side[v] == 1)
                add(source, 2 * v, large);
            if (terminal_side[v] == 2)
                add(2 * v + 1, sink, large);
            for (auto e : r.adj[v]) {
                add(2 * v + 1, 2 * e.to, large);
                if (terminal_side[v] == 1 && terminal_side[e.to] == 2) {
                    ++record.touching_edges;
                    if (record.witness_u == NONE) {
                        record.witness_u = r.ids[v];
                        record.witness_v = r.ids[e.to];
                    }
                }
            }
        }
        std::vector<int> level(N);
        std::vector<U> cursor(N);
        int total = 0;
        while (true) {
            std::fill(level.begin(), level.end(), -1);
            std::vector<U> q{source};
            level[source] = 0;
            for (O at = 0; at < q.size(); ++at)
                for (auto e : net[q[at]])
                    if (e.cap && level[e.to] < 0) {
                        level[e.to] = level[q[at]] + 1;
                        q.push_back(e.to);
                    }
            if (level[sink] < 0)
                break;
            std::fill(cursor.begin(), cursor.end(), 0);
            std::function<int(U, int)> push = [&](U v, int f) {
                if (v == sink)
                    return f;
                for (U &i = cursor[v]; i < net[v].size(); ++i) {
                    auto &e = net[v][i];
                    if (e.cap && level[e.to] == level[v] + 1) {
                        int sent = push(e.to, std::min(f, e.cap));
                        if (sent) {
                            e.cap -= sent;
                            net[e.to][e.rev].cap += sent;
                            return sent;
                        }
                    }
                }
                return 0;
            };
            while (int sent = push(source, large)) {
                total += sent;
                if (total >= large) {
                    record.total = total;
                    record.reason = record.touching_edges
                                        ? "pinned_sets_touch"
                                        : "infinite_flow_without_touching_witness";
                    trace.flows.push_back(record);
                    return Split{};
                }
            }
        }
        auto make = [&](bool maximal) {
            std::vector<uint8_t> seen(N);
            std::vector<U> q{maximal ? sink : source};
            seen[q[0]] = 1;
            for (O at = 0; at < q.size(); ++at)
                for (auto e : net[q[at]]) {
                    bool available = maximal ? net[e.to][e.rev].cap > 0 : e.cap > 0;
                    if (available && !seen[e.to]) {
                        seen[e.to] = 1;
                        q.push_back(e.to);
                    }
                }
            if (maximal)
                for (auto &b : seen)
                    b = !b;
            Split p;
            for (U v = 0; v < n; ++v) {
                if (seen[2 * v] && !seen[2 * v + 1])
                    p.cut.push_back(v);
                else if (seen[2 * v + 1])
                    p.left.push_back(v);
                else
                    p.right.push_back(v);
            }
            double small = double(std::min(p.left.size(), p.right.size())) / n;
            p.score = p.cut.size() + n * std::max(0., balance - small) * 10. +
                      std::abs(double(p.left.size()) - double(p.right.size())) / n * .01;
            if (p.left.empty() || p.right.empty())
                p.score = 1e99;
            return p;
        };
        auto a = make(false), b = make(true);
        auto result = a.score < b.score ? std::move(a) : std::move(b);
        record.total = total;
        record.cut = result.cut.size();
        record.left = result.left.size();
        record.right = result.right.size();
        record.reason = result.score < 1e99 ? "success" : "degenerate_extreme_cut";
        trace.flows.push_back(record);
        return result;
    }
    Split partition(const Region &r, U depth) {
        trace = Trace{};
        const U n = r.ids.size();
        if (n <= terminal) {
            trace.path = "leaf";
            Split p;
            p.cut.resize(n);
            std::iota(p.cut.begin(), p.cut.end(), 0);
            return p;
        }
        std::vector<std::uint8_t> seen(n);
        std::vector<std::vector<U>> components;
        for (U v = 0; v < n; ++v)
            if (!seen[v]) {
                std::vector<U> q{v};
                seen[v] = 1;
                for (O at = 0; at < q.size(); ++at)
                    for (auto e : r.adj[q[at]])
                        if (!seen[e.to]) {
                            seen[e.to] = 1;
                            q.push_back(e.to);
                        }
                components.push_back(std::move(q));
            }
        trace.components = components.size();
        if (components.size() > 1) {
            trace.path = "components";
            Split p;
            std::stable_sort(components.begin(), components.end(),
                             [](auto &a, auto &b) { return a.size() > b.size(); });
            for (auto &c : components) {
                auto &side = p.left.size() < p.right.size() ? p.left : p.right;
                side.insert(side.end(), c.begin(), c.end());
            }
            return p;
        }
        auto d = bfs(r, 0);
        const U a = std::max_element(d.begin(), d.end()) - d.begin();
        d = bfs(r, a);
        const U b = std::max_element(d.begin(), d.end()) - d.begin();
        auto e = bfs(r, b);
        auto ordered = [&](const std::vector<U> &da, const std::vector<U> &db) {
            std::vector<U> result(n);
            std::iota(result.begin(), result.end(), 0);
            std::sort(result.begin(), result.end(), [&](U u, U v) {
                auto ku = std::int64_t(da[u]) - db[u], kv = std::int64_t(da[v]) - db[v];
                return std::tie(ku, r.ids[u]) < std::tie(kv, r.ids[v]);
            });
            return result;
        };
        auto order = ordered(d, e);
        auto best = flow_cut(r, order, balance);
        trace.selected_flow = 0;
        bool retry = fallback_repair && best.score >= 1e99 && !trace.flows.empty() &&
                     trace.flows[0].reason == "pinned_sets_touch";
        U attempt_directions = 4;
        if (retry) {
            bool improved = false;
            U selected_direction = 0;
            std::vector<std::vector<uint8_t>> tried;
            auto signature = [&](const std::vector<U> &axis, double fraction) {
                U pinned = std::max(U(1), U(n * fraction));
                std::vector<uint8_t> key(n);
                for (U i = 0; i < pinned; ++i) {
                    key[axis[i]] = 1;
                    key[axis[n - 1 - i]] = 2;
                }
                // Swapping source/sink exposes the same pair of extreme cuts.
                if (*std::find_if(key.begin(), key.end(), [](auto v) { return v != 0; }) == 2)
                    for (auto &v : key)
                        if (v)
                            v = 3 - v;
                return key;
            };
            tried.push_back(signature(order, balance));
            auto consider = [&](const std::vector<U> &axis, double fraction, U direction) {
                auto key = signature(axis, fraction);
                if (std::find(tried.begin(), tried.end(), key) != tried.end()) {
                    ++stats.duplicate_terminals;
                    return;
                }
                tried.push_back(std::move(key));
                ++stats.extra_flow_calls;
                auto p = flow_cut(r, axis, fraction);
                if (p.score >= 1e99) {
                    ++stats.extra_failures;
                    return;
                }
                bool better = p.score < best.score;
                if (better) {
                    best = std::move(p);
                    trace.selected_flow = trace.flows.size() - 1;
                    improved = true;
                    selected_direction = direction;
                }
            };
            std::vector<U> nearest(n);
            for (U v = 0; v < n; ++v)
                nearest[v] = std::min(d[v], e[v]);
            for (U direction = 1; direction < attempt_directions; ++direction) {
                U seed = 0;
                for (U v = 1; v < n; ++v)
                    if (nearest[v] > nearest[seed] ||
                        (nearest[v] == nearest[seed] && r.ids[v] < r.ids[seed]))
                        seed = v;
                if (!nearest[seed])
                    break;
                auto da = bfs(r, seed);
                U far = std::max_element(da.begin(), da.end()) - da.begin();
                auto db = bfs(r, far);
                auto axis = ordered(da, db);
                ++stats.extra_directions;
                consider(axis, balance, direction);
                for (U v = 0; v < n; ++v)
                    nearest[v] = std::min({nearest[v], da[v], db[v]});
            }
            stats.improved_regions += improved;
            stats.direction_improved_regions += selected_direction != 0;
        }
        if (best.score < 1e99) {
            trace.path = "flow";
            trace.fraction = trace.flows[trace.selected_flow].fraction;
            return best;
        }
        // Dense terminal interactions can make the pinned min-cut infeasible.
        // A minimum vertex cover of a fixed crossing frontier is a safe fallback.
        for (double fraction :
             {balance, (balance + .5) / 2, .5, 1 - (balance + .5) / 2, 1 - balance}) {
            U count = std::max(U(1), std::min(n - 1, U(n * fraction)));
            std::vector<std::uint8_t> side(n, 1);
            for (U i = 0; i < count; ++i)
                side[order[i]] = 0;
            auto p = cover(r, side);
            trace.covers.push_back(
                {fraction, p.score, U(p.cut.size()), U(p.left.size()), U(p.right.size())});
            if (p.score < best.score) {
                trace.path = "cover";
                trace.fraction = fraction;
                best = std::move(p);
            }
        }
        if (best.score >= 1e99) {
            trace.path = "whole_region";
            trace.fraction = -1;
            best = {};
            best.cut.resize(n);
            std::iota(best.cut.begin(), best.cut.end(), 0);
        }
        return best;
    }
    Region child(const Region &r, const std::vector<U> &members) {
        Region out;
        out.ids.reserve(members.size());
        out.adj.resize(members.size());
        std::vector<U> map(r.ids.size(), NONE);
        for (U i = 0; i < members.size(); ++i) {
            map[members[i]] = i;
            out.ids.push_back(r.ids[members[i]]);
        }
        for (U i = 0; i < members.size(); ++i)
            for (auto e : r.adj[members[i]])
                if (map[e.to] != NONE)
                    out.adj[i].push_back({map[e.to], 1});
        return out;
    }
    void recurse(Region r, U parent, U depth, O path) {
        need(depth < 59, "cut hierarchy exceeds 59 path bits");
        U id = tree.parent.size();
        tree.parent.push_back(id ? parent : 0);
        tree.depth.push_back(depth);
        tree.path.push_back(path);
        auto split = partition(r, depth);
        if (fallback_repair && !trace.flows.empty() &&
            trace.flows[0].reason == "pinned_sets_touch") {
            auto &f = trace.flows[0];
            retries.push_back({id, depth, U(r.ids.size()), U(split.cut.size()),
                               U(split.left.size()), U(split.right.size()), trace.selected_flow,
                               f.touching_edges, f.witness_u, f.witness_v, trace.path});
        }
        std::vector<std::uint8_t> side(r.ids.size());
        for (U v : split.left) {
            need(v < side.size() && !side[v], "left partition");
            side[v] = 1;
        }
        for (U v : split.right) {
            need(v < side.size() && !side[v], "right partition");
            side[v] = 2;
        }
        for (U v : split.cut) {
            need(v < side.size() && !side[v], "separator partition");
            side[v] = 3;
            tree.owner[r.ids[v]] = id;
        }
        for (U v = 0; v < side.size(); ++v) {
            need(side[v], "unassigned cut vertex");
            for (auto e : r.adj[v])
                need(!(side[v] == 1 && side[e.to] == 2), "separator has crossing edge");
        }
        Region left = child(r, split.left), right = child(r, split.right);
        r = {};
        split = {};
        if (!left.ids.empty())
            recurse(std::move(left), id, depth + 1, path);
        if (!right.ids.empty())
            recurse(std::move(right), id, depth + 1, path | (O(1) << depth));
    }
};
inline SeparatorTree build_recursive_cut_tree(const Graph &g, CutOptions options, CutBuildStats *stats,
                                        bool repair = true) {
    need(options.balance > 0 && options.balance < .5 && options.leaf_size > 0,
         "invalid recursive-cut options");
    Builder builder(g.n, options, repair);
    Region r;
    r.ids.resize(g.n);
    std::iota(r.ids.begin(), r.ids.end(), 0);
    r.adj.resize(g.n);
    for (U v = 0; v < g.n; ++v)
        for (O e = g.offsets[v]; e < g.offsets[v + 1]; ++e)
            r.adj[v].push_back({g.to[e], 1});
    builder.recurse(std::move(r), 0, 0, 0);
    for (U owner : builder.tree.owner)
        need(owner != NONE, "missing cut owner");
    if (stats)
        *stats = builder.stats;
    return std::move(builder.tree);
}
} // namespace graft::partition_detail
