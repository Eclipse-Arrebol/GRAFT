#include "paper_inputs.hpp"
#include "graft/input.hpp"

#include <array>
#include <set>
#include <string_view>

namespace graft {
namespace {
constexpr U pool_size = 16384;
constexpr std::array<U, 5> seeds{104729, 130363, 155921, 181081, 206369};
constexpr std::array<U, 8> sizes{1, 4, 16, 64, 256, 1024, 4096, 16384};
constexpr std::array<std::string_view, 3> directions{"increase", "decrease", "mixed"};
constexpr U cases_per_distribution = 2 * sizes.size() + 2;

U step(Weight weight) {
    return std::max(1U, weight / 4);
}

bool eligible(const Road &road) {
    // Every selected road must support both directions without clipping.
    return road.w > 1 && O(road.w) + step(road.w) < INF;
}

std::vector<U> bfs_pool(const Graph &graph, const std::vector<U> &arc_road, std::mt19937 &rng) {
    std::vector<uint8_t> seen(graph.n), used(graph.roads.size());
    std::uniform_int_distribution<U> vertex(0, graph.n - 1);
    for (U attempt = 0; attempt < 128; ++attempt) {
        std::fill(seen.begin(), seen.end(), 0);
        std::fill(used.begin(), used.end(), 0);
        U start = vertex(rng);
        std::vector<U> queue{start}, roads;
        seen[start] = 1;
        for (O i = 0; i < queue.size() && roads.size() < pool_size; ++i) {
            U u = queue[i];
            for (O e = graph.offsets[u]; e < graph.offsets[u + 1] && roads.size() < pool_size; ++e) {
                U id = arc_road[e], v = graph.to[e];
                if (!used[id] && eligible(graph.roads[id])) {
                    used[id] = 1;
                    roads.push_back(id);
                }
                if (!seen[v]) {
                    seen[v] = 1;
                    queue.push_back(v);
                }
            }
        }
        if (roads.size() == pool_size)
            return roads;
    }
    throw std::runtime_error("BFS component too small for the paper workload");
}

void write_cases(std::ostream &out, const Graph &graph, U seed, std::string_view distribution,
                 const std::vector<U> &pool) {
    for (U size : sizes) {
        // Draw nested prefixes before sorting. Mixed direction is assigned in road-ID order.
        std::vector<U> chosen(pool.begin(), pool.begin() + size);
        std::sort(chosen.begin(), chosen.end());
        for (auto direction : directions) {
            if (direction == "mixed" && size != 256 && size != 4096)
                continue;
            out << 's' << seed << '_' << distribution << '_' << size << '_' << direction
                << ' ' << size << '\n';
            for (U i = 0; i < size; ++i) {
                const auto &road = graph.roads[chosen[i]];
                bool increase = direction == "increase" || (direction == "mixed" && i % 2 == 0);
                U weight = increase ? road.w + step(road.w) : road.w - step(road.w);
                out << road.u << ' ' << road.v << ' ' << weight << ' ' << road.w << '\n';
            }
        }
    }
}

void write_pairs(const std::filesystem::path &path, const std::vector<Query> &queries) {
    std::ofstream file(path, std::ios::binary);
    write_vec(file, queries);
    file.close();
    need(bool(file), "write paper query pairs");
}
} // namespace

void generate_paper_inputs(const IndexData &data, const std::filesystem::path &output) {
    const auto &graph = data.graph;
    std::vector<U> arc_road(graph.to.size()), candidates;
    for (U id = 0; id < graph.roads.size(); ++id) {
        const auto &road = graph.roads[id];
        arc_road[road.a] = arc_road[road.b] = id;
        if (eligible(road))
            candidates.push_back(id);
    }
    need(candidates.size() >= pool_size, "paper workload needs 16384 eligible weighted roads");

    std::filesystem::create_directories(output);
    std::ofstream cases(output / "cases.txt");
    cases << seeds.size() * 2 * cases_per_distribution << '\n';
    std::uniform_int_distribution<U> select(0, candidates.size() - 1);
    for (U seed : seeds) {
        std::mt19937 rng(seed);
        std::set<U> sampled;
        while (sampled.size() < pool_size)
            sampled.insert(candidates[select(rng)]);
        std::vector<U> uniform(sampled.begin(), sampled.end());
        // Shuffle before taking prefixes so smaller batches do not favor low road IDs.
        std::shuffle(uniform.begin(), uniform.end(), rng);
        auto bfs = bfs_pool(graph, arc_road, rng);
        write_cases(cases, graph, seed, "uniform", uniform);
        write_cases(cases, graph, seed, "bfs", bfs);
    }
    cases.close();
    need(bool(cases), "write paper cases");

    std::mt19937 rng(20261115);
    std::uniform_int_distribution<U> vertex(0, graph.n - 1);
    std::vector<Query> queries(1000000), probes;
    for (auto &query : queries)
        query = {vertex(rng), vertex(rng)};
    for (U i = 0; i < 64; ++i)
        probes.push_back({queries[i % 4].s, queries[i].t});
    write_pairs(output / "queries.bin", queries);
    write_pairs(output / "probes.bin", probes);
}
} // namespace graft
