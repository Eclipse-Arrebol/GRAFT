#include "graft/input.hpp"
#include <set>
namespace graft {
std::vector<InputCase> load_cases(const std::filesystem::path &file) {
    std::ifstream in(file);
    U count;
    need(bool(in >> count), "cases header");
    std::vector<InputCase> result(count);
    for (auto &c : result) {
        U n;
        need(bool(in >> c.name >> n), "case header");
        for (U i = 0; i < n; ++i) {
            U u, v, w, old;
            need(bool(in >> u >> v >> w >> old), "case row");
            c.updates.push_back({u, v, w});
            c.restore.push_back({u, v, old});
        }
    }
    return result;
}
std::vector<Query> load_queries(const std::filesystem::path &file) {
    std::ifstream in(file, std::ios::binary);
    std::vector<Query> queries;
    if (file.extension() == ".bin")
        read_vec(in, queries);
    else {
        O count;
        need(bool(in >> count), "query count");
        queries.resize(count);
        for (auto &q : queries)
            need(bool(in >> q.s >> q.t), "query row");
    }
    return queries;
}
namespace {
std::vector<U> uniform_ids(U roads, U count, U seed) {
    std::mt19937 rng(seed);
    std::set<U> chosen;
    while (chosen.size() < count)
        chosen.insert(rng() % roads);
    return {chosen.begin(), chosen.end()};
}
std::vector<U> bfs_ids(const Graph &graph, U start, U count) {
    std::vector<uint8_t> seen(graph.n), used(graph.roads.size());
    std::vector<U> arc(graph.to.size());
    for (U id = 0; id < graph.roads.size(); ++id)
        arc[graph.roads[id].a] = arc[graph.roads[id].b] = id;
    std::vector<U> queue{start}, out;
    seen[start] = 1;
    for (O at = 0; at < queue.size() && out.size() < count; ++at)
        for (O e = graph.offsets[queue[at]]; e < graph.offsets[queue[at] + 1] && out.size() < count;
             ++e) {
            U id = arc[e], v = graph.to[e];
            if (!used[id]) {
                used[id] = 1;
                out.push_back(id);
            }
            if (!seen[v]) {
                seen[v] = 1;
                queue.push_back(v);
            }
        }
    need(out.size() == count, "BFS component too small for requested batch");
    return out;
}
} // namespace
void generate_inputs(const IndexData &data, const std::filesystem::path &output,
                     const std::filesystem::path &case_template, O query_count, U update_seed,
                     U query_seed) {
    need(data.graph.roads.size() >= 4096, "road benchmark generator needs at least 4096 roads");
    auto cases = load_cases(case_template);
    auto small = uniform_ids(data.graph.roads.size(), 256, update_seed),
         large = uniform_ids(data.graph.roads.size(), 4096, update_seed + 4096);
    std::mt19937 rng(update_seed);
    auto bfs = bfs_ids(data.graph, rng() % data.graph.n, 256);
    std::filesystem::create_directories(output);
    std::ofstream out(output / "cases.txt");
    out << cases.size() << '\n';
    for (auto &c : cases) {
        U n = c.updates.size();
        const auto &ids = c.name.starts_with("bfs") ? bfs : n == 4096 ? large : small;
        need(n <= ids.size(), "case template batch size");
        out << c.name << ' ' << n << '\n';
        for (U i = 0; i < n; ++i) {
            auto road = data.graph.roads[ids[i]];
            bool inc = c.name.ends_with("increase") || (c.name.ends_with("mixed") && i % 2 == 0);
            U delta = std::max(1U, road.w / 4),
              w = inc ? road.w + delta : std::max(1U, road.w - delta);
            out << road.u << ' ' << road.v << ' ' << w << ' ' << road.w << '\n';
        }
    }
    need(bool(out), "generated cases write");
    std::mt19937 query_rng(query_seed);
    std::vector<Query> queries(query_count);
    for (auto &q : queries)
        q = {U(query_rng() % data.graph.n), U(query_rng() % data.graph.n)};
    std::ofstream qfile(output / "queries.bin", std::ios::binary);
    write_vec(qfile, queries);
}
} // namespace graft
