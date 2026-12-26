#pragma once
#include "graft/peeled_index.hpp"
#include <filesystem>
namespace graft {
using IndexData = PrunedIndex;
/// Build topology metadata using degree-one peeling and a balanced separator tree.
/// The fixed defaults are balance 0.20 and leaf size 16. Adjacent pinned
/// terminals trigger a four-axis retry.
IndexData build(Graph graph);
IndexData load(const std::filesystem::path &input);
void save(const IndexData &index, const std::filesystem::path &output);
void save_tree(const IndexData &index, const std::filesystem::path &output);
} // namespace graft
