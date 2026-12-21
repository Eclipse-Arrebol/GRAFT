#include "fixture.hpp"
#include "graft/reference.hpp"
#include "graft/gpu.hpp"
#include <iostream>
int main(int argc, char **argv) {
    try {
        using namespace graft;
        auto data = fixture::wide();
        auto queries = fixture::all_pairs(data);
        if (argc > 1) {
            std::vector<Query> sampled;
            for (U i = 0; i < 96; ++i)
                sampled.push_back(queries[(O(i) * 253) % queries.size()]);
            queries = std::move(sampled);
        }
        ReferenceIndex reference(data);
        const auto initial = reference.values();
        for (auto storage : {Materialization::All, Materialization::BoundaryRows}) {
            GpuIndex gpu(data, storage, GpuOptions{argc > 1 ? 512U : 2048U, 4096, 8});
            auto check = [&]() {
                std::vector<U> matrix(gpu.memory_report().matrix_values);
                gpu.copy_matrices(0, matrix);
                need(matrix == reference.matrices(), "all GPU M");
                std::vector<LabelLocation> locations;
                for (U v = 0; v < data.core.graph.n; ++v)
                    for (U j = 0; j < data.core.length[v]; ++j)
                        locations.push_back({v, j});
                need(gpu.gather_labels(locations) == reference.values(), "all logical GPU labels");
                auto expected = reference.query(queries);
                need(gpu.query(queries, QueryMethod::Direct) == expected, "direct answers");
                need(gpu.query(queries, QueryMethod::GroupedCache) == expected, "cached answers");
            };
            check();
            for (auto mode :
                 {UpdateMode::Full, UpdateMode::IncrementalPush, UpdateMode::IncrementalPull}) {
                gpu.update({}, mode);
                check();
                for (unsigned variant = 0; variant < 3; ++variant) {
                    auto batch = fixture::updates(data, variant),
                         back = fixture::restore(data, batch);
                    reference.update(batch);
                    gpu.update(batch, mode);
                    check();
                    reference.update(back);
                    gpu.update(back, mode);
                    check();
                    need(reference.values() == initial, "restoration");
                }
            }
        }
        // Empty B storage and large forest root distances are separate edge cases.
        for (auto graph : {fixture::bounded_distances(),
                           Graph::make(3, {{0, 1, 3}, {0, 2, 5}, {1, 2, 2}}),
                           Graph::make(7, {{0, 1, 3},
                                           {0, 2, 5},
                                           {0, 3, 800000000},
                                           {1, 2, 2},
                                           {3, 4, 800000000},
                                           {4, 5, 800000000},
                                           {5, 6, 800000000}})}) {
            auto tiny = build(graph);
            ReferenceIndex oracle(tiny);
            auto pairs = fixture::all_pairs(tiny);
            need(oracle.query(pairs) == fixture::dijkstra_answers(graph), "forest Dijkstra");
            for (auto storage : {Materialization::All, Materialization::BoundaryRows}) {
                GpuIndex gpu(tiny, storage, GpuOptions{512, 0, 16});
                for (auto method : {QueryMethod::Direct, QueryMethod::GroupedCache})
                    need(gpu.query(pairs, method) == oracle.query(pairs),
                         "empty B / 64-bit forest query");
                if (graph.n == 7) {
                    std::vector<RoadUpdate> batch{{0, 3, 900000000}, {0, 1, 4}},
                        back{{0, 3, 800000000}, {0, 1, 3}};
                    for (auto mode : {UpdateMode::Full, UpdateMode::IncrementalPush,
                                      UpdateMode::IncrementalPull}) {
                        oracle.update(batch);
                        gpu.update(batch, mode);
                        need(gpu.query(pairs, QueryMethod::Direct) == oracle.query(pairs),
                             "updated 64-bit forest");
                        oracle.update(back);
                        gpu.update(back, mode);
                    }
                }
            }
        }
        std::cout << "check,exact\nforced_global_grouped_push_pull_cache,1\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
