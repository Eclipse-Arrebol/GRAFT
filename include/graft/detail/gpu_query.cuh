#pragma once
#include "graft/detail/gpu_maintenance.cuh"
#include <cub/cub.cuh>
namespace graft::gpu_detail {
struct QTile {
    U vertex, word;
};
__device__ U root_of(ForestView f, U original) {
    U v = f.rank[original];
    return v < f.core ? v : f.root[v - f.core];
}
__device__ U core_lca(DeviceView view, U a, U b) {
    U oa = view.owner[a], ob = view.owner[b],
      level = min(view.nodes[oa].depth, view.nodes[ob].depth);
    O diff = view.paths[oa] ^ view.paths[ob];
    if (diff)
        level = min(level, U(__ffsll(diff) - 1));
    while (view.nodes[oa].depth > level)
        oa = view.parent[oa];
    return oa;
}
// Map original endpoints to core roots and produce LCA sort keys plus original query IDs.
__global__ void qkeys(DeviceView view, ForestView f, const graft::Query *q, U *keys, U *ids,
                      U count) {
    for (U at = blockIdx.x * blockDim.x + threadIdx.x; at < count; at += gridDim.x * blockDim.x) {
        U a = root_of(f, q[at].s), b = root_of(f, q[at].t);
        keys[at] = a == b ? 0 : core_lca(view, a, b);
        ids[at] = at;
    }
}
// Gather query inputs into sorted order. IDs form a permutation; endpoints retain original IDs.
__global__ void qorder(const graft::Query *q, const U *ids, graft::Query *ordered, U count) {
    for (U at = blockIdx.x * blockDim.x + threadIdx.x; at < count; at += gridDim.x * blockDim.x)
        ordered[at] = q[ids[at]];
}
// Atomically merge required non-B row prefixes. Every later tile is expanded at most once per
// chunk.
__global__ void qneeded(DeviceView view, ForestView f, const graft::Query *q, U *needed, U count) {
    for (U at = blockIdx.x * blockDim.x + threadIdx.x; at < count; at += gridDim.x * blockDim.x) {
        U a = root_of(f, q[at].s), b = root_of(f, q[at].t);
        if (a == b)
            continue;
        U node = core_lca(view, a, b), end = min(min(view.length[a], view.length[b]),
                                                 view.nodes[node].prefix + view.nodes[node].s);
        if (view.label_offsets[a] == ~O(0))
            atomicMax(needed + a, min(end, view.nodes[view.owner[a]].prefix));
        if (view.label_offsets[b] == ~O(0))
            atomicMax(needed + b, min(end, view.nodes[view.owner[b]].prefix));
    }
}
// Round needed prefixes to 32-column tiles. Counts and scan outputs use 64-bit offsets.
__global__ void qcounts(const U *needed, O *counts, U n) {
    for (O v = O(blockIdx.x) * blockDim.x + threadIdx.x; v <= n; v += O(gridDim.x) * blockDim.x)
        counts[v] = (needed[v] + 31) / 32;
}
// Emit disjoint (row,word) tasks from exclusive offsets. No two tasks write the same cache tile.
__global__ void qtasks(const O *counts, const O *offsets, QTile *tasks, U n) {
    for (U v = blockIdx.x * blockDim.x + threadIdx.x; v < n; v += gridDim.x * blockDim.x)
        for (U w = 0; w < counts[v]; ++w)
            tasks[offsets[v] + w] = {v, w};
}
// Expand the requested prefix tiles from finalized M+B. Each lane owns a single cache cell.
__global__ void qexpand(DeviceView view, const U *needed, const O *offsets, const QTile *tasks,
                        O count, U *cache) {
    U lane = threadIdx.x & 31;
    for (O at = (O(blockIdx.x) * blockDim.x + threadIdx.x) / 32; at < count;
         at += O(gridDim.x) * blockDim.x / 32) {
        auto task = tasks[at];
        U j = task.word * 32 + lane;
        if (j < needed[task.vertex])
            cache[offsets[task.vertex] * 32 + j] = core_value(view, task.vertex, j);
    }
}
__device__ U qvalue(DeviceView view, U v, U col, const O *offsets, const U *cache) {
    auto n = view.nodes[view.owner[v]];
    if (view.label_offsets[v] == ~O(0) && col < n.prefix)
        return cache[offsets[v] * 32 + col];
    return core_value(view, v, col);
}
// Read materialized rows or cached prefixes and forest distances; produce answers in sorted order.
__global__ void qcached(DeviceView view, ForestView f, const graft::Query *input, const O *offsets,
                        const U *cache, U *out, U count) {
    constexpr U WIDTH = 8;
    U lane = threadIdx.x % WIDTH, mask = 0xffU << ((threadIdx.x % 32) / WIDTH * WIDTH);
    for (O at = (O(blockIdx.x) * blockDim.x + threadIdx.x) / WIDTH; at < count;
         at += O(gridDim.x) * blockDim.x / WIDTH) {
        auto z = input[at];
        U a = f.rank[z.s], b = f.rank[z.t], ra = a < f.core ? a : f.root[a - f.core],
          rb = b < f.core ? b : f.root[b - f.core];
        long long da = distance(f, a), db = distance(f, b);
        U answer = INF;
        if (ra == rb) {
            long long d = da + db - 2 * distance(f, forest_lca(f, a, b));
            answer = d >= INF ? INF : U(d);
        } else if (da < INF && db < INF) {
            U node = core_lca(view, ra, rb),
              end = min(min(view.length[ra], view.length[rb]),
                        view.nodes[node].prefix + view.nodes[node].s),
              best = INF;
            for (U j = lane; j < end; j += WIDTH)
                best = min(best, add(qvalue(view, ra, j, offsets, cache),
                                     qvalue(view, rb, j, offsets, cache)));
            for (U step = 4; step; step >>= 1)
                best = min(best, __shfl_down_sync(mask, best, step, WIDTH));
            answer = add(add(U(da), best), U(db));
        }
        if (!lane)
            out[at] = answer;
    }
}
// Invert the LCA permutation. Each original output ID is written exactly once.
__global__ void qscatter(const U *sorted, const U *ids, U *out, U count) {
    for (U at = blockIdx.x * blockDim.x + threadIdx.x; at < count; at += gridDim.x * blockDim.x)
        out[ids[at]] = sorted[at];
}
struct CachedQuery {
    GpuEngine &engine;
    O budget, capacity_tiles, scratch_bytes = 0, tiles_executed = 0, cells_executed = 0,
                              cache_peak_cells = 0;
    U chunks = 0;
    graft::Query *ordered;
    U *keys[2], *ids[2], *needed, *sorted_answers, *cache;
    O *counts, *offsets;
    QTile *tasks;
    uint8_t *scratch;
    explicit CachedQuery(GpuEngine &source_engine, O force_budget = 0) : engine(source_engine) {
        need(engine.P, "cache for P only");
        cudaDeviceProp prop;
        ck(cudaGetDeviceProperties(&prop, 0), "cache device budget");
        budget = force_budget ? force_budget : ((O(prop.totalGlobalMem) / 256) / 256 * 256);
        capacity_tiles = budget / 128;
        need(capacity_tiles, "cache budget too small");
        ordered = engine.allocate<graft::Query>(engine.query_cap, "query_LCA_ordered");
        for (U i = 0; i < 2; ++i) {
            keys[i] = engine.allocate<U>(engine.query_cap, "query_keys_" + std::to_string(i));
            ids[i] = engine.allocate<U>(engine.query_cap, "query_ids_" + std::to_string(i));
        }
        needed = engine.allocate<U>(O(engine.view.core_n) + 1, "query_needed");
        counts = engine.allocate<O>(O(engine.view.core_n) + 1, "query_tile_counts64");
        offsets = engine.allocate<O>(O(engine.view.core_n) + 1, "query_tile_offsets64");
        sorted_answers = engine.allocate<U>(engine.query_cap, "query_sorted_answers");
        cache = engine.allocate<U>(capacity_tiles * 32, "query_tile_cache");
        tasks = engine.allocate<QTile>(capacity_tiles, "query_tiles");
        size_t a = 0, b = 0;
        ck(cub::DeviceScan::ExclusiveSum(nullptr, a, counts, offsets, O(engine.view.core_n) + 1,
                                         engine.stream),
           "query scan size");
        ck(cub::DeviceRadixSort::SortPairs(nullptr, b, keys[0], keys[1], ids[0], ids[1],
                                           engine.query_cap, 0, 32, engine.stream),
           "query sort size");
        scratch_bytes = std::max(a, b);
        scratch = engine.allocate<uint8_t>(scratch_bytes, "query_CUB_workspace");
    }
    void one(U begin, U count) {
        ck(cudaMemsetAsync(needed, 0, (O(engine.view.core_n) + 1) * 4, engine.stream),
           "query needed clear");
        qneeded<<<std::min(4096U, (count + 255) / 256), 256, 0, engine.stream>>>(
            engine.view, engine.forest, ordered + begin, needed, count);
        qcounts<<<std::min(O(4096), (O(engine.view.core_n) + 256) / 256), 256, 0, engine.stream>>>(
            needed, counts, engine.view.core_n);
        size_t bytes = scratch_bytes;
        ck(cub::DeviceScan::ExclusiveSum(scratch, bytes, counts, offsets, O(engine.view.core_n) + 1,
                                         engine.stream),
           "query scan");
        O total;
        ck(cudaMemcpyAsync(&total, offsets + engine.view.core_n, 8, cudaMemcpyDeviceToHost,
                           engine.stream),
           "query tile demand");
        ck(cudaStreamSynchronize(engine.stream), "query plan");
        // The budget covers recovered values only. Replan each half because
        // endpoints shared across the two halves can require separate tiles.
        if (total > capacity_tiles) {
            need(count > 1, "single query exceeds cache budget");
            U half = count / 2;
            one(begin, half);
            one(begin + half, count - half);
            return;
        }
        ++chunks;
        tiles_executed += total;
        cells_executed += total * 32;
        cache_peak_cells = std::max(cache_peak_cells, total * 32);
        if (total) {
            qtasks<<<std::min(4096U, (engine.view.core_n + 255) / 256), 256, 0, engine.stream>>>(
                counts, offsets, tasks, engine.view.core_n);
            qexpand<<<std::min(O(4096), (total + 3) / 4), 128, 0, engine.stream>>>(
                engine.view, needed, offsets, tasks, total, cache);
        }
        qcached<<<std::min(4096U, (count + 31) / 32), 256, 0, engine.stream>>>(
            engine.view, engine.forest, ordered + begin, offsets, cache, sorted_answers + begin,
            count);
        ck(cudaGetLastError(), "cached query kernels");
    }
    std::vector<U> query_batch(const std::vector<graft::Query> &input) {
        need(input.size() <= engine.query_cap, "cached query capacity");
        tiles_executed = cells_executed = cache_peak_cells = 0;
        chunks = 0;
        std::vector<U> out(input.size());
        if (input.empty())
            return out;
        U n = input.size();
        ck(cudaMemcpyAsync(engine.qinput, input.data(), input.size() * sizeof(graft::Query),
                           cudaMemcpyHostToDevice, engine.stream),
           "cached input");
        qkeys<<<std::min(4096U, (n + 255) / 256), 256, 0, engine.stream>>>(
            engine.view, engine.forest, engine.qinput, keys[0], ids[0], n);
        size_t bytes = scratch_bytes;
        ck(cub::DeviceRadixSort::SortPairs(scratch, bytes, keys[0], keys[1], ids[0], ids[1], n, 0,
                                           32, engine.stream),
           "LCA sort");
        qorder<<<std::min(4096U, (n + 255) / 256), 256, 0, engine.stream>>>(engine.qinput, ids[1],
                                                                            ordered, n);
        one(0, n);
        qscatter<<<std::min(4096U, (n + 255) / 256), 256, 0, engine.stream>>>(
            sorted_answers, ids[1], engine.qoutput, n);
        ck(cudaMemcpyAsync(out.data(), engine.qoutput, input.size() * 4, cudaMemcpyDeviceToHost,
                           engine.stream),
           "cached answers");
        ck(cudaStreamSynchronize(engine.stream), "cached query complete");
        return out;
    }
};
} // namespace graft::gpu_detail
