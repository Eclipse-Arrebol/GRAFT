#include "fixture.hpp"
#include "graft/reference.hpp"
#include <iostream>
void verify(const graft::IndexData &data) {
    using namespace graft;
    ReferenceIndex schur(data), floyd(data, ReferenceClosure::Floyd);
    PrunedCpuIndex labels(data), pareto(data, CpuAlgorithm::ParetoSearch);
    need(schur.values() == data.core.rebuild(data.core.graph), "all induced labels vs Dijkstra");
    need(schur.values() == floyd.values() && schur.matrices() == floyd.matrices(),
         "Schur/Floyd exact");
    auto pairs = fixture::all_pairs(data);
    need(schur.query(pairs) == fixture::dijkstra_answers(data.graph), "all-pairs Dijkstra");
    auto check_searches = [&] {
        auto expected = schur.query(pairs);
        for (auto *search : {&labels, &pareto}) {
            need(search->core_values() == schur.values(), "CPU search induced labels");
            need(search->query_batch(pairs) == expected, "CPU search all-pairs distances");
        }
    };
    check_searches();
    schur.update({});
    floyd.update({});
    need(schur.query(pairs) == fixture::dijkstra_answers(data.graph), "empty update");
    for (unsigned variant = 0; variant < 3; ++variant) {
        auto batch = fixture::updates(data, variant), back = fixture::restore(data, batch);
        Graph metric = data.graph;
        RoadLookup lookup(metric);
        for (auto change : lookup.normalize(metric, batch))
            metric.set(change);
        labels.update(batch);
        pareto.update(batch);
        schur.update(batch);
        floyd.update(batch);
        need(schur.values() == data.core.rebuild(data.core_metric(metric)),
             "updated induced labels");
        need(schur.values() == floyd.values() && schur.matrices() == floyd.matrices(),
             "updated Schur/Floyd");
        need(schur.query(pairs) == fixture::dijkstra_answers(metric), "updated all-pairs");
        check_searches();
        labels.update(back);
        pareto.update(back);
        schur.update(back);
        floyd.update(back);
        check_searches();
        need(schur.query(pairs) == fixture::dijkstra_answers(data.graph), "restored all-pairs");
    }
}

void verify_sequence() {
    using namespace graft;
    // Equal paths through 1 and 2, a pendant road, and an isolated vertex.
    auto data = build(Graph::make(6, {{0, 1, 5}, {0, 2, 5}, {1, 3, 5}, {2, 3, 5}, {3, 4, 9}}));
    data.core.distance = data.core.rebuild(data.core.graph);
    auto pairs = fixture::all_pairs(data);
    auto initial = fixture::dijkstra_answers(data.graph);
    // Archived drivers label these selectors as author measurements.
    for (auto algorithm : {CpuAlgorithm::AuthorLabelSearch, CpuAlgorithm::AuthorParetoSearch}) {
        try {
            PrunedCpuIndex reserved(data, algorithm);
            throw std::runtime_error("author selector accepted by a native CPU index");
        } catch (const std::invalid_argument &) {
            // Expected for an unavailable implementation.
        }
    }
    for (auto algorithm : {CpuAlgorithm::ReferenceLabelSearch, CpuAlgorithm::ParetoSearch}) {
        PrunedCpuIndex index(data, algorithm);
        ReferenceIndex oracle(data);
        need(index.update({}).changed_roads == 0, "empty CPU batch");
        const std::vector<std::vector<RoadUpdate>> batches{
            {{0, 1, 12}, {1, 3, 11}},
            {{0, 1, 3}, {1, 3, 1}, {3, 4, 2}},
            {{0, 2, 14}, {2, 0, 1}, {1, 3, 15}, {2, 3, 1}, {3, 4, 12}},
        };
        for (const auto &batch : batches) {
            oracle.update(batch);
            index.update(batch);
            need(index.core_values() == oracle.values(), "sequential CPU labels");
            need(index.query_batch(pairs) == oracle.query(pairs), "sequential CPU answers");
        }
        bool rejected = false;
        try {
            index.update({{0, 1, 10}, {0, 5, 10}});
        } catch (const std::runtime_error &) {
            rejected = true;
        }
        need(rejected && index.query_batch(pairs) == oracle.query(pairs), "invalid CPU batch");
        index.reset();
        need(index.core_values() == data.core.distance && index.query_batch(pairs) == initial,
             "reset materialized CPU index");
    }
}

int main() {
    try {
        verify_sequence();
        verify(fixture::wide());
        auto bounded = graft::build(fixture::bounded_distances());
        verify(bounded);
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
