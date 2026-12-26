#include "graft/index_data.hpp"
#include "graft/detail/metadata_io.hpp"

namespace graft {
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
    SeparatorTree tree{index.core.owner, index.core.cut_parent, index.core.cut_depth,
                 index.core.cut_path};
    index_detail::save_tree(output, tree);
}
} // namespace graft
