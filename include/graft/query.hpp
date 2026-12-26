#pragma once
#include "graft/graph.hpp"

namespace graft {
// Endpoints are original graph vertex IDs.
struct Query {
    U s, t;
};
} // namespace graft
