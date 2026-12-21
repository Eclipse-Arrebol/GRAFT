#include "fixture.hpp"
#include "graft/reference.hpp"
#include <iostream>
void verify(const graft::IndexData &data) {
    using namespace graft;
    ReferenceIndex schur(data), floyd(data, ReferenceClosure::Floyd);
    need(schur.values() == data.core.rebuild(data.core.graph), "all induced labels vs Dijkstra");
    need(schur.values() == floyd.values() && schur.matrices() == floyd.matrices(),
         "Schur/Floyd exact");
    auto pairs = fixture::all_pairs(data);
    need(schur.query(pairs) == fixture::dijkstra_answers(data.graph), "all-pairs Dijkstra");
    schur.update({});
    floyd.update({});
    need(schur.query(pairs) == fixture::dijkstra_answers(data.graph), "empty update");
    for (unsigned variant = 0; variant < 3; ++variant) {
        auto batch = fixture::updates(data, variant), back = fixture::restore(data, batch);
        Graph metric = data.graph;
        RoadLookup lookup(metric);
        for (auto change : lookup.normalize(metric, batch))
            metric.set(change);
        schur.update(batch);
        floyd.update(batch);
        need(schur.values() == data.core.rebuild(data.core_metric(metric)),
             "updated induced labels");
        need(schur.values() == floyd.values() && schur.matrices() == floyd.matrices(),
             "updated Schur/Floyd");
        need(schur.query(pairs) == fixture::dijkstra_answers(metric), "updated all-pairs");
        schur.update(back);
        floyd.update(back);
        need(schur.query(pairs) == fixture::dijkstra_answers(data.graph), "restored all-pairs");
    }
}
int main() {
    try {
        verify(fixture::wide());
        auto bounded = graft::build(fixture::bounded_distances());
        graft::ReferenceIndex oracle(bounded);
        graft::need(oracle.values() == bounded.core.rebuild(bounded.core.graph),
                    "saturated restricted labels");
        graft::need(oracle.query(1, 2) == 2 && oracle.query(1, 4) == graft::INF,
                    "short finite distance and disconnected pair");
        for (graft::U seed = 1; seed <= 12; ++seed) {
            std::mt19937 rng(seed);
            std::vector<graft::Road> roads;
            graft::U n = 25 + seed;
            for (graft::U a = 0; a < n; ++a)
                for (graft::U b = a + 1; b < n; ++b)
                    if (rng() % 19 == 0)
                        roads.push_back({a, b, graft::U(1 + rng() % 100)});
            if (roads.empty())
                roads.push_back({0, 1, 1});
            verify(graft::build(graft::Graph::make(n, std::move(roads))));
        }
        std::cout << "check,exact\nCPU_Dijkstra_Schur_Floyd,1\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
