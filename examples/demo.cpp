#include "graft/input.hpp"
#ifdef GRAFT_DEMO_CUDA
#include "graft/gpu.hpp"
#else
#include "graft/cpu.hpp"
#endif

#include <array>
#include <iostream>

int main(int argc, char **argv) {
    using namespace graft;
    try {
        need(argc == 4, "usage: graft_demo GRAPH CASES QUERIES");
        auto data = build(load_graph(argv[1]));
        const auto cases = load_cases(argv[2]);
        const auto queries = load_queries(argv[3]);
        const std::array expected{
            std::vector<Weight>{7, 9, 11, INF, 7, 0},
            std::vector<Weight>{10, 12, 16, INF, 7, 0},
            std::vector<Weight>{2, 4, 11, INF, 7, 0},
            std::vector<Weight>{10, 11, 5, INF, 7, 0},
        };
        need(cases.size() + 1 == expected.size(), "unexpected example case count");

#ifdef GRAFT_DEMO_CUDA
        GpuOptions options;
        options.cache_budget_bytes = 64ULL << 20;
        GpuIndex index(data, Materialization::BoundaryRows, options);
        auto update = [&](const auto &batch) { index.update(batch, UpdateMode::IncrementalPull); };
        auto query = [&] {
            auto answers = index.query(queries, QueryMethod::Direct);
            need(answers == index.query(queries, QueryMethod::GroupedCache),
                 "direct and grouped answers differ");
            return answers;
        };
#else
        PrunedCpuIndex labels(data);
        PrunedCpuIndex pareto(data, CpuAlgorithm::ParetoSearch);
        auto update = [&](const auto &batch) {
            labels.update(batch);
            pareto.update(batch);
        };
        auto query = [&] {
            auto answers = labels.query_batch(queries);
            need(answers == pareto.query_batch(queries), "CPU search answers differ");
            return answers;
        };
#endif

        auto report = [&](const std::string &state, const std::vector<Weight> &want) {
            auto answers = query();
            need(answers == want, "unexpected distances for " + state);
            for (std::size_t i = 0; i < queries.size(); ++i) {
                std::cout << state << ',' << queries[i].s << ',' << queries[i].t << ',';
                if (answers[i] == INF)
                    std::cout << "INF\n";
                else
                    std::cout << answers[i] << '\n';
            }
        };
        std::cout << "state,source,target,distance\n";
        report("initial", expected.front());
        for (std::size_t i = 0; i < cases.size(); ++i) {
            update(cases[i].updates);
            report(cases[i].name, expected[i + 1]);
            update(cases[i].restore);
            need(query() == expected.front(), "case restoration differs from the initial metric");
        }
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
