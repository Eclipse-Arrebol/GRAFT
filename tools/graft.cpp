#include "graft/input.hpp"
#include "paper_inputs.hpp"
#include "graft/reference.hpp"
#ifdef GRAFT_WITH_CUDA
#include "graft/gpu.hpp"
#endif
#include <iostream>
#include <iomanip>
#include <cstdlib>
#include <sys/wait.h>
namespace {
std::string shell_quote(const std::string &s) {
    std::string out = "'";
    for (char c : s)
        out += c == '\'' ? "'\\''" : std::string(1, c);
    return out + "'";
}
#ifdef GRAFT_WITH_CUDA
graft::Materialization storage(const std::string &s) {
    graft::need(s == "all" || s == "p", "storage must be all or p");
    return s == "all" ? graft::Materialization::All : graft::Materialization::BoundaryRows;
}
graft::UpdateMode mode(const std::string &s) {
    if (s == "full")
        return graft::UpdateMode::Full;
    if (s == "push")
        return graft::UpdateMode::IncrementalPush;
    graft::need(s == "pull", "mode must be full, push, or pull");
    return graft::UpdateMode::IncrementalPull;
}
#endif
} // namespace
int main(int argc, char **argv) {
    try {
        std::vector<std::string> args;
        std::string wrapper;
        for (int i = 1; i < argc; ++i)
            if (std::string(argv[i]) == "--wrapper-command") {
                graft::need(i + 1 < argc, "wrapper command");
                wrapper = argv[++i];
            } else
                args.emplace_back(argv[i]);
        if (!wrapper.empty()) {
            std::string command = wrapper + " " + shell_quote(argv[0]);
            for (auto &s : args)
                command += " " + shell_quote(s);
            int status = std::system(command.c_str());
            return status == -1 ? 1 : WIFEXITED(status) ? WEXITSTATUS(status) : 1;
        }
        graft::need(!args.empty(), "commands: prepare, generate, generate-paper-inputs, update-bench, query-bench, check");
        auto command = args[0];
        if (command == "--help" || command == "help") {
            std::cout
                << "prepare INPUT OUTPUT_DIR [--normalized-output GRAPH]\n"
                << "generate INDEX OUTPUT_DIR CASE_TEMPLATE [QUERY_COUNT]\n"
                << "generate-paper-inputs INDEX OUTPUT_DIR\n"
                << "update-bench INDEX CASES all|p full|push|pull ROUNDS\n"
                << "query-bench INDEX QUERIES all|p direct|grouped_cache ROUNDS [CACHE_BYTES]\n"
                << "check INDEX [CASES all|p full|push|pull]\n"
                << "Prefix any command with --wrapper-command 'WRAPPER ARGS'. No wrapper is built "
                   "in.\n";
            return 0;
        }
        if (command == "prepare") {
            graft::need(args.size() == 3 || args.size() == 5,
                      "prepare INPUT OUTPUT_DIR [--normalized-output GRAPH]");
            auto graph = graft::load_graph(args[1]);
            if (args.size() == 5) {
                graft::need(args[3] == "--normalized-output", "normalized output option");
                graft::save_graph(graph, args[4]);
            }
            auto data = graft::build(std::move(graph));
            std::filesystem::create_directories(args[2]);
            graft::save(data, std::filesystem::path(args[2]) / "metadata.bin");
            graft::save_tree(data, std::filesystem::path(args[2]) / "tree.structure");
            std::cout << "vertices,core_vertices,label_values\n"
                      << data.graph.n << ',' << data.core.graph.n << ',' << data.core.offsets.back()
                      << '\n';
            return 0;
        }
        graft::need(args.size() >= 2, "index argument");
        auto data = graft::load(args[1]);
        if (command == "generate-paper-inputs") {
            graft::need(args.size() == 3, "generate-paper-inputs INDEX OUTPUT_DIR");
            graft::generate_paper_inputs(data, args[2]);
            std::cout << "cases,queries,probes\n180,1000000,64\n";
            return 0;
        }
        if (command == "generate") {
            graft::need(args.size() == 4 || args.size() == 5,
                      "generate INDEX OUTPUT CASE_TEMPLATE [QUERIES]");
            graft::generate_inputs(data, args[2], args[3],
                                 args.size() == 5 ? std::stoull(args[4]) : 1000000);
            std::cout << "generated,queries\n1," << (args.size() == 5 ? args[4] : "1000000")
                      << '\n';
            return 0;
        }
        if (command == "check" && args.size() == 2) {
            graft::ReferenceIndex reference(data);
            graft::need(reference.values() == data.core.rebuild(data.core.graph),
                      "CPU induced labels differ Dijkstra");
            std::cout << "check,values,exact\nCPU_Dijkstra," << reference.values().size() << ",1\n";
            return 0;
        }
#ifdef GRAFT_WITH_CUDA
        if (command == "update-bench") {
            graft::need(args.size() == 6, "update-bench INDEX CASES STORAGE MODE ROUNDS");
            auto cases = graft::load_cases(args[2]);
            graft::GpuIndex gpu(data, storage(args[3]));
            auto selected = mode(args[4]);
            int rounds = std::stoi(args[5]);
            graft::need(rounds > 0, "rounds");
            std::cout << "case,storage,mode,round,wall_us\n" << std::setprecision(12);
            for (auto &c : cases)
                for (int round = -1; round < rounds; ++round) {
                    auto start = graft::Clock::now();
                    gpu.update(c.updates, selected);
                    double elapsed = graft::micros(start);
                    if (round >= 0)
                        std::cout << c.name << ',' << args[3] << ',' << args[4] << ',' << round
                                  << ',' << elapsed << '\n';
                    gpu.update(c.restore, selected);
                }
            return 0;
        }
        if (command == "query-bench") {
            graft::need(args.size() == 6 || args.size() == 7,
                      "query-bench INDEX QUERIES STORAGE METHOD ROUNDS [CACHE_BYTES]");
            auto queries = graft::load_queries(args[2]);
            graft::GpuOptions options;
            options.cache_budget_bytes = args.size() == 7 ? std::stoull(args[6]) : 0;
            graft::GpuIndex gpu(data, storage(args[3]), options);
            graft::need(args[4] == "direct" || args[4] == "grouped_cache", "query method");
            auto method =
                args[4] == "direct" ? graft::QueryMethod::Direct : graft::QueryMethod::GroupedCache;
            int rounds = std::stoi(args[5]);
            graft::need(rounds > 0, "rounds");
            std::vector<graft::U> expected;
            std::cout << "queries,storage,method,round,wall_us,peak_bytes\n"
                      << std::setprecision(12);
            for (int round = -1; round < rounds; ++round) {
                auto start = graft::Clock::now();
                auto answers = gpu.query(queries, method);
                double elapsed = graft::micros(start);
                if (round == -1)
                    expected = answers;
                else {
                    graft::need(answers == expected, "repeated query answers");
                    std::cout << queries.size() << ',' << args[3] << ',' << args[4] << ',' << round
                              << ',' << elapsed << ',' << gpu.memory_report().peak_bytes << '\n';
                }
            }
            return 0;
        }
        if (command == "check") {
            graft::need(args.size() == 5, "check INDEX CASES STORAGE MODE");
            graft::ReferenceIndex reference(data);
            graft::GpuIndex gpu(data, storage(args[3]));
            auto cases = graft::load_cases(args[2]);
            auto selected = mode(args[4]);
            std::vector<graft::LabelLocation> locations;
            for (graft::U v = 0; v < data.core.graph.n; ++v)
                for (graft::U j = 0; j < data.core.length[v]; ++j)
                    locations.push_back({v, j});
            auto verify = [&](const std::string &state) {
                std::vector<graft::U> matrix(gpu.memory_report().matrix_values);
                gpu.copy_matrices(0, matrix);
                graft::need(matrix == reference.matrices() &&
                              gpu.gather_labels(locations) == reference.values(),
                          "CPU/GPU full arrays differ");
                std::cout << state << ',' << reference.values().size() << ",1\n";
            };
            std::cout << "state,labels,exact\n";
            verify("initial");
            for (auto &c : cases) {
                reference.update(c.updates);
                gpu.update(c.updates, selected);
                verify(c.name);
                reference.update(c.restore);
                gpu.update(c.restore, selected);
                verify("restored");
            }
            return 0;
        }
#else
        if (command == "update-bench" || command == "query-bench" || command == "check")
            throw std::runtime_error(
                "This command needs GRAFT_ENABLE_CUDA=ON; CPU-only check accepts INDEX alone");
#endif
        throw std::runtime_error("unknown command; use --help");
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
