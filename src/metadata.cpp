#include "graft/index_data.hpp"
#include "graft/detail/metadata_io.hpp"
#include <zlib.h>
#include <memory>
#include <sstream>
namespace graft {
Graph load_graph(const std::filesystem::path &input) {
    std::unique_ptr<gzFile_s, decltype(&gzclose)> handle(
        gzopen(input.string().c_str(), "rb"), gzclose);
    gzFile file = handle.get();
    need(file, "cannot open input graph");
    gzbuffer(file, 1 << 20);
    char line[4096];
    U vertices = 0;
    O declared = 0, records = 0;
    bool dimacs = false, header = false;
    std::vector<Road> roads;
    while (gzgets(file, line, sizeof(line))) {
        if (line[0] == 'c' || line[0] == '\n' || line[0] == '\r' || line[0] == '#')
            continue;
        std::istringstream row(line);
        if (!header) {
            if (line[0] == 'p') {
                std::string tag, type;
                need(bool(row >> tag >> type >> vertices >> declared) && type == "sp",
                     "DIMACS header");
                dimacs = true;
            } else {
                need(bool(row >> vertices >> declared), "normalized graph header");
            }
            need(vertices > 0, "empty graph");
            roads.reserve(declared);
            header = true;
            continue;
        }
        U u, v, weight;
        if (dimacs) {
            char tag;
            need(bool(row >> tag >> u >> v >> weight) && tag == 'a' && u && v && u <= vertices &&
                     v <= vertices && weight && weight < 99999999,
                 "DIMACS arc");
            --u;
            --v;
        } else {
            need(bool(row >> u >> v >> weight) && u < vertices && v < vertices && weight &&
                     weight < INF,
                 "normalized road");
        }
        ++records;
        if (u == v)
            continue;
        if (u > v)
            std::swap(u, v);
        roads.push_back({u, v, weight});
    }
    int error;
    gzerror(file, &error);
    need(error == Z_OK || error == Z_STREAM_END, "gzip integrity");
    need(gzclose(handle.release()) == Z_OK && header && records == declared, "graph record count");
    std::sort(roads.begin(), roads.end(),
              [](auto a, auto b) { return std::tie(a.u, a.v, a.w) < std::tie(b.u, b.v, b.w); });
    O count = 0;
    for (O i = 0; i < roads.size(); ++i)
        if (!count || roads[i].u != roads[count - 1].u || roads[i].v != roads[count - 1].v)
            roads[count++] = roads[i];
    roads.resize(count);
    return Graph::make(vertices, std::move(roads));
}
void save_graph(const Graph &graph, const std::filesystem::path &output) {
    std::ofstream file(output);
    file << graph.n << ' ' << graph.roads.size() << '\n';
    for (auto road : graph.roads)
        file << road.u << ' ' << road.v << ' ' << road.w << '\n';
    need(bool(file), "write normalized graph");
}
IndexData build(Graph graph) {
    auto contraction = contraction_detail::contract(graph);
    auto core = contraction_detail::core_graph(graph, contraction);
    auto tree = partition_detail::build_recursive_cut_tree(core, CutOptions{}, nullptr, true);
    contraction = {};
    core = {};
    return index_detail::assemble(std::move(graph), tree);
}
IndexData load(const std::filesystem::path &input) {
    return index_detail::load_metadata(input);
}
void save(const IndexData &index, const std::filesystem::path &output) {
    index_detail::save_metadata(output, index);
}
void save_tree(const IndexData &index, const std::filesystem::path &output) {
    CutTree tree{index.core.owner, index.core.cut_parent, index.core.cut_depth,
                 index.core.cut_path};
    index_detail::save_tree(output, tree);
}
} // namespace graft
