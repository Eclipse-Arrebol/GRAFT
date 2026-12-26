#pragma once
#include "graft/graph.hpp"

namespace graft {
// Each vertex belongs to one ordered separator bag.
struct SeparatorTree {
    std::vector<U> owner, parent, depth;
    std::vector<O> path;
};
} // namespace graft
