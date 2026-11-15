#pragma once
#include "graft/stl/pruned.hpp"
#include <filesystem>
namespace stl {
using IndexData = PrunedIndex;
using VertexId = U;
using Weight = U;
using Offset = O;
// Normalize roads to zero-based, undirected, sorted unique endpoint pairs,
// keeping the minimum weight of parallel arcs and retaining isolated vertices.
Graph load_graph(const std::filesystem::path &input);
void save_graph(const Graph &graph, const std::filesystem::path &output);
// The only builder: iterative degree-one contraction, balance .20, leaf 16,
// original BFS axis, and four-axis retry only for adjacent pinned terminals.
IndexData build(Graph graph);
IndexData load(const std::filesystem::path &input);
void save(const IndexData &index, const std::filesystem::path &output);
void save_tree(const IndexData &index, const std::filesystem::path &output);
} // namespace stl
