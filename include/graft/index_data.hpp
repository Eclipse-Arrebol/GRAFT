#pragma once
#include "graft/pruned.hpp"
#include <filesystem>
namespace graft {
using IndexData = PrunedIndex;
using VertexId = U;
using Weight = U;
using Offset = O;
// Normalize roads to zero-based, undirected, sorted unique endpoint pairs,
// keeping the minimum weight of parallel arcs and retaining isolated vertices.
Graph load_graph(const std::filesystem::path &input);
void save_graph(const Graph &graph, const std::filesystem::path &output);
/// Build topology metadata using degree-one peeling and a balanced separator tree.
/// The fixed defaults are balance 0.20 and leaf size 16. Adjacent pinned
/// terminals trigger a four-axis retry.
IndexData build(Graph graph);
IndexData load(const std::filesystem::path &input);
void save(const IndexData &index, const std::filesystem::path &output);
void save_tree(const IndexData &index, const std::filesystem::path &output);
} // namespace graft
