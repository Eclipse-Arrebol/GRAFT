#include "graft/stl/gpu.hpp"
#include "graft/stl/detail/query.cuh"
namespace stl {
using gpu_detail::ck;
struct GpuIndex::Impl {
    const IndexData &data;
    detail::Hierarchy layout;
    gpu_detail::GpuEngine engine;
    std::unique_ptr<gpu_detail::CachedQuery> cache;
    GpuOptions options;
    Impl(const IndexData &index, Materialization storage, GpuOptions opts)
        : data(index), layout(index.core),
          engine(index, layout, storage == Materialization::BoundaryRows, false,
                 opts.shared_memory_limit_bytes, opts.bag_rows_per_group),
          options(opts) {
        engine.initialize();
    }
};
GpuIndex::GpuIndex(const IndexData &data, Materialization storage, GpuOptions options)
    : impl_(std::make_unique<Impl>(data, storage, options)) {}
GpuIndex::~GpuIndex() = default;
GpuIndex::GpuIndex(GpuIndex &&) noexcept = default;
GpuIndex &GpuIndex::operator=(GpuIndex &&) noexcept = default;
void GpuIndex::update(const std::vector<RoadUpdate> &batch, UpdateMode mode) {
    auto &engine = impl_->engine;
    U policy = mode == UpdateMode::IncrementalPush ? 0 : 4;
    // A CUDA Graph captures the view by value. Never reuse a graph captured for
    // a different notification policy; this is the phase-2 driver's behavior.
    if (mode != UpdateMode::Full && engine.view.policy != policy) {
        for (auto &[key, graph] : engine.graphs)
            cudaGraphExecDestroy(graph);
        engine.graphs.clear();
        engine.view.policy = policy;
    }
    engine.full = mode == UpdateMode::Full;
    engine.update(batch);
}
std::vector<Weight> GpuIndex::query(const std::vector<Query> &batch, QueryMethod method) {
    auto &p = *impl_;
    if (method == QueryMethod::Direct || !p.engine.P)
        return p.engine.query_batch(batch);
    if (!p.cache)
        p.cache = std::make_unique<gpu_detail::CachedQuery>(p.engine, p.options.cache_budget_bytes);
    return p.cache->query_batch(batch);
}
MemoryReport GpuIndex::memory_report() const {
    const auto &e = impl_->engine;
    MemoryReport report;
    report.current_bytes = e.current;
    report.peak_bytes = e.peak;
    report.maintenance_bytes = e.maintenance_bytes;
    report.matrix_values = e.matrix_cells;
    report.stored_label_values = e.label_cells;
    report.logical_label_values = impl_->data.core.offsets.back();
    for (const auto &allocation : e.ledger)
        report.allocations.push_back({allocation.name, allocation.bytes});
    return report;
}
void GpuIndex::copy_matrices(Offset begin, std::span<Weight> output) const {
    const auto &e = impl_->engine;
    need(begin <= e.matrix_cells && output.size() <= e.matrix_cells - begin, "matrix copy bounds");
    ck(cudaMemcpy(output.data(), e.view.matrix + begin, output.size_bytes(),
                  cudaMemcpyDeviceToHost),
       "matrix download");
}
void GpuIndex::copy_stored_labels(Offset begin, std::span<Weight> output) const {
    const auto &e = impl_->engine;
    need(begin <= e.label_cells && output.size() <= e.label_cells - begin, "label copy bounds");
    ck(cudaMemcpy(output.data(), e.view.labels + begin, output.size_bytes(),
                  cudaMemcpyDeviceToHost),
       "label download");
}
// Input: valid core (vertex,column) locations. Output: exact logical STL values.
// Each lane writes a unique slot; P expands only the requested value from M+B.
__global__ void gather_requested(gpu_detail::DeviceView view, const LabelLocation *locations,
                                 Weight *output, Offset count) {
    for (Offset i = Offset(blockIdx.x) * blockDim.x + threadIdx.x; i < count;
         i += Offset(gridDim.x) * blockDim.x) {
        const auto location = locations[i];
        output[i] = gpu_detail::core_value(view, location.vertex, location.column);
    }
}
std::vector<Weight> GpuIndex::gather_labels(std::span<const LabelLocation> locations) const {
    for (auto location : locations)
        if (location.vertex >= impl_->data.core.graph.n ||
            location.column >= impl_->data.core.length[location.vertex])
            throw std::out_of_range("logical label location");
    std::vector<Weight> result(locations.size());
    if (locations.empty())
        return result;
    LabelLocation *input = nullptr;
    Weight *output = nullptr;
    ck(cudaMalloc(&input, locations.size_bytes()), "gather input");
    try {
        ck(cudaMalloc(&output, result.size() * sizeof(Weight)), "gather output");
        ck(cudaMemcpyAsync(input, locations.data(), locations.size_bytes(), cudaMemcpyHostToDevice,
                           impl_->engine.stream),
           "gather upload");
        gather_requested<<<4096, 256, 0, impl_->engine.stream>>>(impl_->engine.view, input, output,
                                                                 result.size());
        ck(cudaMemcpyAsync(result.data(), output, result.size() * sizeof(Weight),
                           cudaMemcpyDeviceToHost, impl_->engine.stream),
           "gather download");
        ck(cudaStreamSynchronize(impl_->engine.stream), "gather complete");
    } catch (...) {
        if (output)
            cudaFree(output);
        cudaFree(input);
        throw;
    }
    cudaFree(output);
    cudaFree(input);
    return result;
}
} // namespace stl
