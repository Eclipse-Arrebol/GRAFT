#pragma once
#include "graft/stl/index.hpp"
#include <unordered_map>

namespace stl {
struct RoadUpdate {
    U u, v, weight;
};
struct UpdateResult {
    O changed_roads = 0;
};

class RoadLookup {
    std::unordered_map<O, U> ids_;
    static O key(U u, U v) {
        if (u > v)
            std::swap(u, v);
        return (O(u) << 32) | v;
    }

  public:
    explicit RoadLookup(const Graph &g) {
        ids_.reserve(g.roads.size());
        for (U id = 0; id < g.roads.size(); ++id) {
            auto r = g.roads[id];
            need(ids_.emplace(key(r.u, r.v), id).second, "duplicate road");
        }
    }
    std::vector<Change> normalize(const Graph &g, const std::vector<RoadUpdate> &raw) const {
        std::vector<std::pair<U, U>> assignments;
        assignments.reserve(raw.size());
        // Validate every row before applying any final assignment.
        for (auto r : raw) {
            need(r.u < g.n && r.v < g.n && r.u != r.v && r.weight > 0 && r.weight < INF,
                 "invalid road update");
            auto it = ids_.find(key(r.u, r.v));
            need(it != ids_.end(), "update requires an existing road");
            assignments.push_back({it->second, r.weight});
        }
        return canonical(g, assignments);
    }
};
} // namespace stl
