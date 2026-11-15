#include "fixture.hpp"
#include "graft/stl/reference.hpp"
#include <iostream>
void verify(const stl::IndexData &data) {
    using namespace stl;
    ReferenceIndex schur(data), floyd(data, ReferenceClosure::Floyd);
    need(schur.values() == data.core.rebuild(data.core.graph), "all induced labels vs Dijkstra");
    need(schur.values() == floyd.values() && schur.matrices() == floyd.matrices(),
         "Schur/Floyd exact");
    auto pairs = fixture::all_pairs(data);
    need(schur.query(pairs) == fixture::dijkstra_answers(data.graph), "all-pairs Dijkstra");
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
        for (stl::U seed = 1; seed <= 12; ++seed) {
            std::mt19937 rng(seed);
            std::vector<stl::Road> roads;
            stl::U n = 25 + seed;
            for (stl::U a = 0; a < n; ++a)
                for (stl::U b = a + 1; b < n; ++b)
                    if (rng() % 19 == 0)
                        roads.push_back({a, b, stl::U(1 + rng() % 100)});
            if (roads.empty())
                roads.push_back({0, 1, 1});
            verify(stl::build(stl::Graph::make(n, std::move(roads))));
        }
        std::cout << "check,exact\nCPU_Dijkstra_Schur_Floyd,1\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
