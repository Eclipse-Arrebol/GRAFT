#pragma once
#include "graft/stl/index_data.hpp"
#include "graft/stl/detail/metadata_io.hpp"
namespace fixture {
inline stl::IndexData wide() {
    using namespace stl;
    CutTree tree;
    tree.owner.resize(117);
    tree.parent = {0, 0, 1, 1, 0, 4};
    tree.depth = {0, 1, 2, 2, 1, 2};
    tree.path = {0, 0, 0, 2, 1, 1};
    std::vector<std::pair<U, U>> ranges{{0, 10},  {10, 53},  {53, 61},
                                        {61, 69}, {69, 109}, {109, 117}};
    for (U id = 0; id < ranges.size(); ++id)
        for (U v = ranges[id].first; v < ranges[id].second; ++v)
            tree.owner[v] = id;
    std::map<std::pair<U, U>, U> edges;
    auto edge = [&](U u, U v) {
        if (u > v)
            std::swap(u, v);
        edges[{u, v}] = 1 + (u * 13 + v * 7) % 100;
    };
    for (auto [first, last] : ranges)
        for (U u = first; u < last; ++u)
            for (U v = u + 1; v < last; ++v)
                edge(u, v);
    for (U v = 10; v < 53; ++v)
        edge(v, v % 10);
    for (U v = 69; v < 109; ++v)
        edge(v, v % 10);
    for (U v = 53; v < 69; ++v)
        for (U u = 10; u < 53; ++u)
            edge(u, v);
    for (U v = 109; v < 117; ++v)
        for (U u = 69; u < 109; ++u)
            edge(u, v);
    std::vector<U> parents{10, 117, 117, 118, 109, 121, 122, 0, 124, 124, 125, 127};
    for (U i = 0; i < parents.size(); ++i)
        edge(117 + i, parents[i]);
    std::vector<Road> roads;
    for (auto [ends, w] : edges)
        roads.push_back({ends.first, ends.second, w});
    return index_detail::assemble(Graph::make(129, std::move(roads)), tree);
}
inline std::vector<stl::Query> all_pairs(const stl::IndexData &data) {
    std::vector<stl::Query> queries;
    for (stl::U a = 0; a < data.graph.n; ++a)
        for (stl::U b = 0; b < data.graph.n; ++b)
            queries.push_back({a, b});
    return queries;
}
inline std::vector<stl::Weight> dijkstra_answers(const stl::Graph &graph) {
    std::vector<stl::Weight> answers;
    for (stl::U source = 0; source < graph.n; ++source) {
        auto distance = stl::dijkstra(graph, source);
        answers.insert(answers.end(), distance.begin(), distance.end());
    }
    return answers;
}
inline std::vector<stl::RoadUpdate> updates(const stl::IndexData &data, unsigned variant) {
    std::vector<stl::RoadUpdate> batch;
    for (stl::U id = 0; id < data.graph.roads.size(); ++id)
        if (id < 64 || data.road_target[id] >= data.core.graph.roads.size()) {
            auto road = data.graph.roads[id];
            stl::U delta = std::max(1U, road.w / 4);
            bool increase = variant == 0 || (variant == 2 && id % 2 == 0);
            batch.push_back(
                {road.u, road.v, increase ? road.w + delta : std::max(1U, road.w - delta)});
        }
    auto road = data.graph.roads.front();
    batch.push_back({road.v, road.u, road.w + 1});
    batch.push_back({road.u, road.v, road.w + 2});
    return batch;
}
inline std::vector<stl::RoadUpdate> restore(const stl::IndexData &data,
                                            const std::vector<stl::RoadUpdate> &batch) {
    stl::RoadLookup lookup(data.graph);
    std::vector<stl::RoadUpdate> result;
    for (auto change : lookup.normalize(data.graph, batch)) {
        auto road = data.graph.roads[change.road];
        result.push_back({road.u, road.v, road.w});
    }
    return result;
}
} // namespace fixture
