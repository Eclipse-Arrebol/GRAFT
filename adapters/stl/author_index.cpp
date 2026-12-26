#include "author_index.hpp"
#include "road_network.h"
#include <mutex>
namespace graft::adapters::stl {
namespace {
std::mutex author_mutex;
bool author_active = false;
} // namespace
struct AuthorIndex::Impl {
    const Index &index;
    road_network::Graph graph;
    std::unique_ptr<road_network::ContractionIndex> labels;
    std::vector<road_network::distance_t *> rows;
    std::vector<U> last_roads;
    Impl(const Index &i) : index(i), graph(i.graph.n) {
        for (auto r : i.graph.roads)
            graph.add_edge(r.u + 1, r.v + 1, r.w, true);
        std::vector<road_network::CutIndex> ci(O(i.graph.n) + 1);
        for (U v = 0; v < i.graph.n; ++v) {
            auto &c = ci[v + 1];
            U b = i.owner[v];
            c.partition = i.cut_path[b];
            c.cut_level = i.cut_depth[b];
            for (O j = i.segment_offsets[v]; j < i.segment_offsets[v + 1]; ++j)
                c.dist_index.push_back(std::min(i.segment_ends[j], i.length[v]));
            c.distances.resize(i.length[v]);
            for (U j = 0; j < i.length[v]; ++j) {
                U value = i.distance[i.offsets[v] + j];
                c.distances[j] = value >= INF ? road_network::infinity : value;
            }
        }
        labels = std::make_unique<road_network::ContractionIndex>(ci);
        rows.resize(i.graph.n);
        for (U v = 0; v < i.graph.n; ++v)
            rows[v] = labels->get_contraction_label(v + 1).cut_index.distances();
    }
};
AuthorIndex::AuthorIndex(const Index &i) {
    std::lock_guard<std::mutex> lock(author_mutex);
    need(!author_active, "The upstream STL graph permits one live index per process");
    impl = std::make_unique<Impl>(i);
    author_active = true;
}
AuthorIndex::~AuthorIndex() {
    impl.reset();
    std::lock_guard<std::mutex> lock(author_mutex);
    author_active = false;
}
void AuthorIndex::reset() {
    auto &x = *impl;
    for (U id : x.last_roads) {
        auto r = x.index.graph.roads[id];
        x.graph.update_edge(r.u + 1, r.v + 1, r.w);
        x.graph.update_edge(r.v + 1, r.u + 1, r.w);
    }
    x.last_roads.clear();
    for (U v = 0; v < x.index.graph.n; ++v)
        for (U j = 0; j < x.index.length[v]; ++j) {
            U value = x.index.distance[x.index.offsets[v] + j];
            x.rows[v][j] = value >= INF ? road_network::infinity : value;
        }
}
void AuthorIndex::update(const std::vector<Change> &batch, bool pareto) {
    auto &x = *impl;
    using Batch =
        std::vector<std::pair<std::pair<road_network::distance_t, road_network::distance_t>,
                              std::pair<road_network::NodeID, road_network::NodeID>>>;
    Batch inc, dec;
    inc.reserve(batch.size());
    dec.reserve(batch.size());
    for (auto c : batch) {
        auto r = x.index.graph.roads[c.road];
        x.last_roads.push_back(c.road);
        auto entry =
            std::make_pair(std::make_pair(c.old_w, c.new_w), std::make_pair(r.u + 1, r.v + 1));
        if (c.new_w > c.old_w)
            inc.push_back(entry);
        else
            dec.push_back(entry);
    }
    if (!inc.empty()) {
        if (pareto)
            x.graph.ParetoSearchInc(*x.labels, inc);
        else
            x.graph.LabelSearchInc(*x.labels, inc);
    }
    if (!dec.empty()) {
        if (pareto)
            x.graph.ParetoSearchDec(*x.labels, dec);
        else
            x.graph.LabelSearchDec(*x.labels, dec);
    }
}
std::vector<U> AuthorIndex::values() const {
    auto &x = *impl;
    std::vector<U> out(x.index.distance.size());
    for (U v = 0; v < x.index.graph.n; ++v)
        for (U j = 0; j < x.index.length[v]; ++j)
            out[x.index.offsets[v] + j] = std::min<U>(INF, x.rows[v][j]);
    return out;
}
U AuthorIndex::query(U s, U t) const {
    if (s == t)
        return 0;
    auto &x = *impl;
    U best = INF;
    for (U j = 0; j < x.index.common(s, t); ++j)
        best = std::min(best, plus(x.rows[s][j], x.rows[t][j]));
    return best;
}
} // namespace graft::adapters::stl
