#pragma once
#include "graft/index_data.hpp"
namespace graft {
struct InputCase {
    std::string name;
    std::vector<RoadUpdate> updates, restore;
};
std::vector<InputCase> load_cases(const std::filesystem::path &file);
std::vector<Query> load_queries(const std::filesystem::path &file);
void generate_inputs(const IndexData &data, const std::filesystem::path &output,
                     const std::filesystem::path &case_template, Offset query_count = 1000000,
                     U update_seed = 20261103, U query_seed = 20261115);
} // namespace graft
