#pragma once
#include "graft/index_data.hpp"

namespace graft {
/// Generate the seeded update cases, uniform queries, and probe pairs used by
/// the paper's standalone workload. Requires at least 16,384 eligible roads.
void generate_paper_inputs(const IndexData &data, const std::filesystem::path &output);
} // namespace graft
