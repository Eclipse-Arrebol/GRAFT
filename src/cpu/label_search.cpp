#include "graft/cpu.hpp"
#ifdef GRAFT_WITH_STL_ADAPTER
#include "author_index.hpp"
#endif

namespace graft {
CpuAlgorithm default_cpu_algorithm() {
#ifdef GRAFT_WITH_STL_ADAPTER
    return CpuAlgorithm::AuthorParetoSearch;
#else
    return CpuAlgorithm::ReferenceLabelSearch;
#endif
}
const char *algorithm_name(CpuAlgorithm a) {
    switch (a) {
    case CpuAlgorithm::ReferenceLabelSearch:
        return "cpu-reference-ls";
    case CpuAlgorithm::AuthorLabelSearch:
        return "cpu-author-ls";
    case CpuAlgorithm::AuthorParetoSearch:
        return "cpu-author-ps";
    }
    throw std::invalid_argument("Unknown CPU maintenance algorithm");
}
struct CpuIndex::Impl {
    const Index &index;
    Graph metric;
    RoadLookup lookup;
    CpuAlgorithm algorithm;
    std::unique_ptr<LabelSearch> reference;
#ifdef GRAFT_WITH_STL_ADAPTER
    std::unique_ptr<adapters::stl::AuthorIndex> author;
#endif
    Impl(const Index &i, CpuAlgorithm a)
        : index(i), metric(i.graph), lookup(i.graph), algorithm(a) {
        if (a == CpuAlgorithm::ReferenceLabelSearch)
            reference = std::make_unique<LabelSearch>(i);
        else {
#ifdef GRAFT_WITH_STL_ADAPTER
            author = std::make_unique<adapters::stl::AuthorIndex>(i);
#else
            throw std::invalid_argument(
                "Set GRAFT_ENABLE_STL_ADAPTER=ON and GRAFT_STL_SOURCE_DIR to use author STL maintenance");
#endif
        }
    }
};
CpuIndex::CpuIndex(const Index &i, CpuAlgorithm a) : impl_(std::make_unique<Impl>(i, a)) {}
CpuIndex::~CpuIndex() = default;
CpuIndex::CpuIndex(CpuIndex &&) noexcept = default;
CpuIndex &CpuIndex::operator=(CpuIndex &&) noexcept = default;
UpdateResult CpuIndex::update(const std::vector<RoadUpdate> &updates) {
    auto &p = *impl_;
    auto changes = p.lookup.normalize(p.metric, updates);
    if (changes.empty())
        return {};
    if (p.reference)
        p.reference->update(changes);
#ifdef GRAFT_WITH_STL_ADAPTER
    else
        p.author->update(changes, p.algorithm == CpuAlgorithm::AuthorParetoSearch);
#endif
    for (auto c : changes)
        p.metric.set(c);
    return {changes.size()};
}
U CpuIndex::query(U source, U target) const {
    auto &p = *impl_;
    need(source < p.metric.n && target < p.metric.n, "invalid query vertex");
    if (p.reference)
        return p.index.query(p.reference->d, source, target);
#ifdef GRAFT_WITH_STL_ADAPTER
    return p.author->query(source, target);
#else
    throw std::logic_error("No CPU implementation");
#endif
}
std::vector<U> CpuIndex::query_batch(const std::vector<Query> &queries) const {
    std::vector<U> out;
    out.reserve(queries.size());
    for (auto q : queries) {
        out.push_back(query(q.s, q.t));
    }
    return out;
}
std::vector<U> CpuIndex::values() const {
    if (impl_->reference)
        return impl_->reference->d;
#ifdef GRAFT_WITH_STL_ADAPTER
    return impl_->author->values();
#else
    throw std::logic_error("No CPU implementation");
#endif
}
void CpuIndex::reset() {
    auto &p = *impl_;
    p.metric = p.index.graph;
    if (p.reference)
        p.reference->reset();
#ifdef GRAFT_WITH_STL_ADAPTER
    else
        p.author->reset();
#endif
}
} // namespace graft
