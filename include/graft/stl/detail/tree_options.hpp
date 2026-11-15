#pragma once
#include "graft/stl/index.hpp"
namespace stl {
// Internal constants for the single canonical tree builder.
struct CutOptions {
    double balance = 0.20;
    U leaf_size = 16;
};
struct CutBuildStats {
    O flow_calls = 0, extra_flow_calls = 0, extra_failures = 0, improved_regions = 0;
    O extra_directions = 0, duplicate_terminals = 0, direction_improved_regions = 0;
};
} // namespace stl
