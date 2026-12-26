#pragma once
#include "graft/peeled_index.hpp"
namespace graft::index_detail {
using namespace graft;
inline Index metadata64(Graph g, const SeparatorTree &tree) {
    Index x;
    x.graph = std::move(g);
    x.owner = tree.owner;
    x.cut_parent = tree.parent;
    x.cut_depth = tree.depth;
    x.cut_path = tree.path;
    U n = x.graph.n, k = x.cut_parent.size();
    need(n && k && x.owner.size() == n && x.cut_depth.size() == k && x.cut_path.size() == k,
         "cut dimensions");
    std::vector<std::vector<U>> bags(k);
    for (U v = 0; v < n; ++v) {
        need(x.owner[v] < k, "vertex cut");
        bags[x.owner[v]].push_back(v);
    }
    x.cut_end.resize(k);
    x.length.resize(n);
    x.parent.assign(n, NONE);
    std::vector<U> last(k, NONE);
    for (U b = 0; b < k; ++b) {
        need(b == 0 ? x.cut_parent[b] == b : x.cut_parent[b] < b, "cut parent order");
        U p = x.cut_parent[b], base = b == 0 ? 0 : x.cut_end[p], previous = b == 0 ? NONE : last[p];
        for (U j = 0; j < bags[b].size(); ++j) {
            U v = bags[b][j];
            x.length[v] = base + j + 1;
            x.parent[v] = previous;
            previous = v;
        }
        last[b] = previous;
        x.cut_end[b] = base + bags[b].size();
    }
    // Verify that every original edge joins comparable cut owners. This is
    // essential: a local column index must identify the same ancestor at
    // both ends whenever both rows contain that column.
    for (auto e : x.graph.roads) {
        U a = x.owner[e.u], b = x.owner[e.v];
        while (x.cut_depth[a] > x.cut_depth[b])
            a = x.cut_parent[a];
        while (x.cut_depth[b] > x.cut_depth[a])
            b = x.cut_parent[b];
        need(a == b, "original edge crosses separator siblings");
    }
    x.segment_offsets.assign(O(n) + 1, 0);
    for (U v = 0; v < n; ++v)
        x.segment_offsets[v + 1] = x.segment_offsets[v] + x.cut_depth[x.owner[v]] + 1;
    x.segment_ends.resize(x.segment_offsets.back());
    for (U v = 0; v < n; ++v) {
        U b = x.owner[v];
        for (;;) {
            x.segment_ends[x.segment_offsets[v] + x.cut_depth[b]] = x.cut_end[b];
            if (b == 0)
                break;
            b = x.cut_parent[b];
        }
    }
    x.offsets.assign(O(n) + 1, 0);
    x.word_offsets.assign(O(n) + 1, 0);
    for (U v = 0; v < n; ++v) {
        need(x.length[v] > 0 && x.length[v] < 32767, "row length");
        x.offsets[v + 1] = x.offsets[v] + x.length[v];
        x.word_offsets[v + 1] = x.word_offsets[v] + (x.length[v] + 31) / 32;
        x.max_length = std::max(x.max_length, x.length[v]);
    }
    return x;
}
} // namespace graft::index_detail
