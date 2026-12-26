#include "graft/cpu.hpp"

namespace graft {
CpuAlgorithm default_cpu_algorithm() {
    return CpuAlgorithm::ReferenceLabelSearch;
}

const char *algorithm_name(CpuAlgorithm algorithm) {
    switch (algorithm) {
    case CpuAlgorithm::ReferenceLabelSearch:
        return "cpu-reference-ls";
    case CpuAlgorithm::ParetoSearch:
        return "cpu-reference-ps";
    case CpuAlgorithm::AuthorLabelSearch:
        return "cpu-author-ls";
    case CpuAlgorithm::AuthorParetoSearch:
        return "cpu-author-ps";
    }
    throw std::invalid_argument("Unknown CPU maintenance algorithm");
}

namespace {
// Pareto Search from Koehler, Farhan and Wang (EDBT 2025), adapted to
// GRAFT's flattened label rows and batch repair. See docs/third-party.md.
struct ParetoSearch {
    struct Path {
        Weight distance;
        VertexId vertex;
        U columns;
        bool operator>(const Path &other) const {
            return distance > other.distance;
        }
    };

    std::vector<U> settled;
    std::vector<VertexId> touched;

    explicit ParetoSearch(U vertices) : settled(vertices) {}

    // A path can serve only the shared ancestor prefix of all its vertices.
    // Shorter paths settle that prefix first. A longer path can still reach
    // deeper columns if it avoids vertices with shorter label rows.
    void traverse(LabelSearch &labels, VertexId source, VertexId first, Weight weight,
                  bool increasing) {
        const auto &index = labels.index;
        const auto &graph = labels.graph;
        std::priority_queue<Path, std::vector<Path>, std::greater<Path>> paths;
        paths.push({weight, first, std::min(index.length[source], index.length[first])});
        while (!paths.empty()) {
            auto [distance, vertex, columns] = paths.top();
            paths.pop();
            U begin = settled[vertex];
            if (begin >= columns)
                continue;
            if (begin == 0)
                touched.push_back(vertex);
            settled[vertex] = columns;

            U active = 0;
            for (U column = begin; column < columns; ++column) {
                Weight candidate = plus(distance, labels.d[index.offsets[source] + column]);
                if (candidate == INF)
                    continue;
                Weight &current = labels.d[index.offsets[vertex] + column];
                if (increasing) {
                    // A tie can invalidate any continuation of this old shortest path.
                    if (candidate != current)
                        continue;
                    labels.add<false>(vertex, column);
                } else {
                    if (candidate >= current)
                        continue;
                    current = candidate;
                }
                active = column + 1;
            }
            if (!active)
                continue;
            for (Offset edge = graph.offsets[vertex]; edge < graph.offsets[vertex + 1]; ++edge) {
                VertexId next = graph.to[edge];
                U limit = std::min(active, index.length[next]);
                Weight length = plus(distance, graph.weight[edge]);
                if (limit > settled[next] && length < INF)
                    paths.push({length, next, limit});
            }
        }
        for (VertexId vertex : touched)
            settled[vertex] = 0;
        touched.clear();
    }

    void update(LabelSearch &labels, const std::vector<Change> &changes) {
        labels.affected.clear();
        for (auto change : changes) {
            if (change.new_w <= change.old_w)
                continue;
            const auto &road = labels.graph.roads[change.road];
            traverse(labels, road.u, road.v, change.old_w, true);
            traverse(labels, road.v, road.u, change.old_w, true);
        }
        labels.repair_increases<false>(changes);

        // Each decrease starts from exact labels for the preceding metric.
        // This also covers shortest paths that use multiple changed roads.
        for (auto change : changes) {
            if (change.new_w >= change.old_w)
                continue;
            labels.graph.set(change);
            const auto &road = labels.graph.roads[change.road];
            traverse(labels, road.u, road.v, change.new_w, false);
            traverse(labels, road.v, road.u, change.new_w, false);
        }
    }
};
} // namespace

struct CpuIndex::Impl {
    RoadLookup lookup;
    LabelSearch labels;
    std::unique_ptr<ParetoSearch> pareto;

    Impl(const Index &index, CpuAlgorithm algorithm) : lookup(index.graph), labels(index) {
        if (algorithm == CpuAlgorithm::ParetoSearch)
            pareto = std::make_unique<ParetoSearch>(index.graph.n);
    }
};

CpuIndex::CpuIndex(const Index &index, CpuAlgorithm algorithm) {
    if (algorithm == CpuAlgorithm::AuthorLabelSearch || algorithm == CpuAlgorithm::AuthorParetoSearch)
        throw std::invalid_argument("Author benchmarks require the archived research build");
    if (algorithm != CpuAlgorithm::ReferenceLabelSearch && algorithm != CpuAlgorithm::ParetoSearch)
        throw std::invalid_argument("Unknown CPU maintenance algorithm");
    impl_ = std::make_unique<Impl>(index, algorithm);
}
CpuIndex::~CpuIndex() = default;
CpuIndex::CpuIndex(CpuIndex &&) noexcept = default;
CpuIndex &CpuIndex::operator=(CpuIndex &&) noexcept = default;

UpdateResult CpuIndex::update(const std::vector<RoadUpdate> &updates) {
    auto &p = *impl_;
    auto changes = p.lookup.normalize(p.labels.graph, updates);
    if (changes.empty())
        return {};
    if (p.pareto)
        p.pareto->update(p.labels, changes);
    else
        p.labels.update(changes);
    return {changes.size()};
}

U CpuIndex::query(U source, U target) const {
    const auto &labels = impl_->labels;
    need(source < labels.graph.n && target < labels.graph.n, "invalid query vertex");
    return labels.index.query(labels.d, source, target);
}

std::vector<U> CpuIndex::query_batch(const std::vector<Query> &queries) const {
    std::vector<U> out;
    out.reserve(queries.size());
    for (auto q : queries)
        out.push_back(query(q.s, q.t));
    return out;
}

std::vector<U> CpuIndex::values() const {
    return impl_->labels.d;
}

void CpuIndex::reset() {
    impl_->labels.reset();
}
} // namespace graft
