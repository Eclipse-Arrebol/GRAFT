#pragma once
#include "graft/detail/metadata_io.hpp"
#include "graft/detail/hierarchy.hpp"
#include <cuda_runtime.h>
#include <map>
#include <memory>
#include <span>
namespace graft::gpu_detail {
using namespace graft::index_detail;
using graft::detail::Hierarchy;
inline void ck(cudaError_t e, const char *w) {
    if (e != cudaSuccess)
        throw std::runtime_error(std::string(w) + ": " + cudaGetErrorString(e));
}
constexpr U UP_THREADS = 512, UP_WARPS = 16, DOWN_THREADS = 128, ROW_TILE = 16;
// s: bag size, b: external boundary size, k=b+s. All offsets count elements.
struct NodeDescriptor {
    U s, b, k, prefix, child[2], depth, route;
    O bag, boundary, mapping[2], matrix, words, scratch;
};
struct DownTask {
    U node, word;
};
static_assert(sizeof(O) == 8 && sizeof(NodeDescriptor::matrix) == 8, "64-bit device addressing");
struct DeviceView {
    U N, levels, core_n;
    bool selected;
    U policy = 4;
    const O *row_words;
    U *row_bits;
    O row_bit_cells;
    const U *frozen_bits = nullptr;
    const NodeDescriptor *nodes;
    const U *parent, *bag, *boundary, *length, *owner, *position, *road_owner, *base, *mapping;
    const O *paths, *label_offsets, *consumer_offsets;
    const U *consumers;
    const O *offsets[3];
    const U *static_ids[3];
    U *queues[3], *counts[3];
    U *dirty, *changed, *bits, *roads, *matrix, *labels, *scratch;
};
// Reserve INF for unreachable or unrepresentable distances. Widen before testing the sum.
__device__ inline U add(U a, U b) {
    return a >= INF || b >= INF || O(a) + b >= INF ? INF : a + b;
}
__device__ void mark(DeviceView view, U id) {
    if (atomicCAS(view.dirty + id, 0U, 1U))
        return;
    auto n = view.nodes[id];
    U slot = atomicAdd(view.counts[n.route] + n.depth, 1U);
    view.queues[n.route][view.offsets[n.route][n.depth] + slot] = id;
}
// Apply normalized core-road weights and enqueue their owners. Dirty CAS makes each queue entry
// unique.
__global__ void commit_core(DeviceView view, const Change *batch, U count, bool full) {
    for (O i = O(blockIdx.x) * blockDim.x + threadIdx.x; i < count;
         i += O(gridDim.x) * blockDim.x) {
        auto c = batch[i];
        view.roads[c.road] = c.new_w;
        if (!full)
            mark(view, view.road_owner[c.road]);
    }
}
template <bool WARP> __device__ void barrier() {
    if constexpr (WARP)
        __syncwarp();
    else
        __syncthreads();
}
template <bool WARP> __device__ bool any(bool b) {
    if constexpr (WARP)
        return __any_sync(0xffffffff, b);
    else
        return __syncthreads_or(b);
}
template <bool WARP, bool FULL> __device__ void close(DeviceView view, U id, U *m) {
    auto n = view.nodes[id];
    U tid = WARP ? (threadIdx.x & 31) : threadIdx.x, stride = WARP ? 32 : blockDim.x;
    O kk = O(n.k) * n.k;
    U *tri = m + kk;
    for (O cell = tid; cell < kk; cell += stride) {
        U a = cell / n.k, c = cell % n.k, value = a == c ? 0 : INF,
          road = view.base[n.matrix + cell];
        if (road != NONE)
            value = min(value, view.roads[road]);
        for (U side = 0; side < 2; ++side)
            if (n.child[side] != NONE) {
                U i = view.mapping[n.mapping[side] + a], j = view.mapping[n.mapping[side] + c];
                if (i != NONE && j != NONE) {
                    auto child = view.nodes[n.child[side]];
                    value = min(value, view.matrix[child.matrix + O(i) * child.k + j]);
                }
            }
        m[cell] = value;
    }
    barrier<WARP>();
    // Eliminate the bag in reverse order. Before pivot i, the remaining paths admit
    // only later pivots, so row i is the suffix snapshot for hub i. Synchronize
    // before reusing the pivot row and between steps. The owning warp or block
    // updates only the bag block D and leaves the boundary blocks for the products.
    for (U i = n.s; i-- > 0;) {
        U p = n.b + i;
        O start = O(i) * (2 * O(n.s) - i + 1) / 2;
        for (U j = i + tid; j < n.s; j += stride)
            tri[start + j - i] = m[O(p) * n.k + n.b + j];
        barrier<WARP>();
        for (O cell = tid; cell < O(n.s) * n.s; cell += stride) {
            U a = cell / n.s, c = cell % n.s;
            if (a != i && c != i) {
                O at = O(n.b + a) * n.k + n.b + c;
                m[at] = min(m[at], add(m[O(n.b + a) * n.k + p], m[O(p) * n.k + n.b + c]));
            }
        }
        barrier<WARP>();
    }
    // Output-cell tiles, with pivot dimension processed in fixed chunks of 16.
    // The original boundary-to-bag weights remain available in the transposed block
    // while the two products compute the cross block X and boundary summary Y.
    for (O cell = tid; cell < O(n.b) * n.s; cell += stride) {
        U a = cell / n.s, c = cell % n.s, value = INF;
        for (U tile = 0; tile < n.s; tile += 16)
            for (U p = tile; p < min(n.s, tile + 16); ++p)
                value = min(value, add(m[O(n.b + p) * n.k + a], m[O(n.b + p) * n.k + n.b + c]));
        m[O(a) * n.k + n.b + c] = value;
    }
    barrier<WARP>();
    for (O cell = tid; cell < O(n.b) * n.b; cell += stride) {
        U a = cell / n.b, c = cell % n.b, value = m[O(a) * n.k + c];
        for (U tile = 0; tile < n.s; tile += 16)
            for (U p = tile; p < min(n.s, tile + 16); ++p)
                value = min(value, add(m[O(a) * n.k + n.b + p], m[O(n.b + p) * n.k + c]));
        m[O(a) * n.k + c] = value;
    }
    barrier<WARP>();
    for (O cell = tid; cell < O(n.b) * n.s; cell += stride) {
        U a = cell / n.s, c = cell % n.s;
        m[O(n.b + c) * n.k + a] = m[O(a) * n.k + n.b + c];
    }
    // The final closure can use earlier bag vertices. Restore the saved
    // suffix distances for T so each label obeys its hub's descendant domain.
    for (O cell = tid; cell < O(n.s) * n.s; cell += stride) {
        U a = cell / n.s, c = cell % n.s, i = min(a, c), j = max(a, c);
        m[O(n.b + a) * n.k + n.b + c] = tri[O(i) * (2 * O(n.s) - i + 1) / 2 + j - i];
    }
    barrier<WARP>();
    bool changed = false, bb = false;
    for (O cell = tid; cell < kk; cell += stride) {
        U value = m[cell];
        if constexpr (!FULL) {
            bool d = view.matrix[n.matrix + cell] != value;
            changed |= d;
            bb |= d && cell / n.k < n.b && cell % n.k < n.b;
        }
        view.matrix[n.matrix + cell] = value;
    }
    // The parent sees only Y. A change elsewhere in M still invalidates local labels.
    bool a = any<WARP>(changed), b = any<WARP>(bb);
    if (!tid) {
        view.changed[id] = FULL || a;
        if constexpr (!FULL)
            if (b && id)
                mark(view, view.parent[id]);
    }
    barrier<WARP>();
}
// Read child BB summaries and local roads; write this depth's M and change flags. Children are
// already final.
template <bool FULL> __global__ void up_shared(DeviceView view, U depth, U small_stride) {
    extern __shared__ U s[];
    U warp = threadIdx.x / 32;
    O little = FULL ? view.offsets[0][depth + 1] - view.offsets[0][depth] : view.counts[0][depth];
    const U *ids = FULL ? view.static_ids[0] : view.queues[0];
    for (O at = O(blockIdx.x) * UP_WARPS + warp; at < little; at += O(gridDim.x) * UP_WARPS)
        close<true, FULL>(view, ids[view.offsets[0][depth] + at], s + O(warp) * small_stride);
    __syncthreads();
    O count = FULL ? view.offsets[1][depth + 1] - view.offsets[1][depth] : view.counts[1][depth];
    ids = FULL ? view.static_ids[1] : view.queues[1];
    for (O at = blockIdx.x; at < count; at += gridDim.x)
        close<false, FULL>(view, ids[view.offsets[1][depth] + at], s);
}
// Same closure as up_shared, with a private global workspace per large node. One CTA owns each
// matrix.
template <bool FULL> __global__ void up_global(DeviceView view, U depth) {
    O count = FULL ? view.offsets[2][depth + 1] - view.offsets[2][depth] : view.counts[2][depth];
    const U *ids = FULL ? view.static_ids[2] : view.queues[2];
    for (O at = blockIdx.x; at < count; at += gridDim.x) {
        U id = ids[view.offsets[2][depth] + at];
        close<false, FULL>(view, id, view.scratch + view.nodes[id].scratch);
    }
}
template <bool FULL> __device__ void put(DeviceView view, U node, U v, U col, U value) {
    O at = view.label_offsets[v] + col;
    if constexpr (FULL)
        view.labels[at] = value;
    else {
        bool changed = (view.policy == 2 || view.policy == 3) || view.labels[at] != value;
        view.labels[at] = value;
        // Push sends changed columns to the regions that consume this boundary row.
        if (view.policy != 1 && view.policy != 3 && changed)
            for (O i = view.consumer_offsets[v]; i < view.consumer_offsets[v + 1]; ++i) {
                U target = view.consumers[i];
                atomicOr(view.bits + view.nodes[target].words + (col >> 5), 1U << (col & 31));
            }
    }
}
// Read finalized M and ancestor rows; write grouped bag rows. Column words have one task per node.
template <bool FULL>
__global__ void down(DeviceView view, const DownTask *tasks, O begin, O end,
                     const O *selected_begin, const U *selected_pos, U row_tile) {
    extern __shared__ U cross[];
    for (O at = begin + blockIdx.x; at < end; at += gridDim.x) {
        auto task = tasks[at];
        auto n = view.nodes[task.node];
        O first = selected_begin[task.node];
        U rows = selected_begin[task.node + 1] - first, start = task.word * 32,
          valid = start < n.prefix ? min(32U, n.prefix - start) : 0,
          validmask = valid == 32 ? 0xffffffffU : ((1U << valid) - 1),
          mask = (FULL || view.changed[task.node])
                     ? validmask
                     : (valid ? ((view.frozen_bits ? view.frozen_bits[n.words + task.word]
                                                   : view.bits[n.words + task.word]) &
                                 validmask)
                              : 0);
        bool bag = (FULL || view.changed[task.node]) && task.word == 0;
        if (!mask && !bag)
            continue;
        for (U offset = 0; offset < rows; offset += row_tile) {
            U take = min(row_tile, rows - offset);
            if (bag)
                for (U row = 0; row < take; ++row) {
                    U p = selected_pos[first + offset + row], v = view.bag[n.bag + p];
                    for (U j = threadIdx.x; j <= p; j += blockDim.x)
                        put<FULL>(view, task.node, v, n.prefix + j,
                                  view.matrix[n.matrix + O(n.b + j) * n.k + n.b + p]);
                }
            if (mask) {
                for (O cell = threadIdx.x; cell < O(n.b) * take; cell += blockDim.x)
                    cross[cell] = view.matrix[n.matrix + O(cell / take) * n.k + n.b +
                                              selected_pos[first + offset + cell % take]];
                __syncthreads();
                U lane = threadIdx.x & 31, warp = threadIdx.x / 32, col = start + lane;
                if (mask & (1U << lane)) {
                    U best[4] = {INF, INF, INF, INF};
                    for (U q = 0; q < n.b; ++q) {
                        U v = view.boundary[n.boundary + q];
                        if (col >= view.length[v])
                            continue;
                        U scalar = view.labels[view.label_offsets[v] + col];
                        for (U r = 0; r < 4; ++r) {
                            U row = warp + r * 4;
                            if (row < take)
                                best[r] = min(best[r], add(scalar, cross[O(q) * take + row]));
                        }
                    }
                    for (U r = 0; r < 4; ++r) {
                        U row = warp + r * 4;
                        if (row < take)
                            put<FULL>(view, task.node,
                                      view.bag[n.bag + selected_pos[first + offset + row]], col,
                                      best[r]);
                    }
                }
            }
            __syncthreads();
        }
    }
}
// Pull merges change masks from boundary rows at completed ancestor depths.
// Each row word has a single writer. A changed interface matrix invalidates
// local labels even when no incoming boundary row changed.
template <bool FULL>
__global__ void down_pull(DeviceView view, const DownTask *tasks, O begin, O end,
                          const O *selected_begin, const U *selected_pos, U row_tile) {
    extern __shared__ U cross[];
    for (O at = begin + blockIdx.x; at < end; at += gridDim.x) {
        auto task = tasks[at];
        auto n = view.nodes[task.node];
        O first = selected_begin[task.node];
        U rows = selected_begin[task.node + 1] - first, start = task.word * 32,
          lane = threadIdx.x & 31, warp = threadIdx.x / 32;
        U incoming = 0;
        if constexpr (!FULL) {
            if (!view.changed[task.node])
                for (U b = threadIdx.x; b < n.b; b += blockDim.x) {
                    U v = view.boundary[n.boundary + b];
                    if (start < view.length[v])
                        incoming |= view.row_bits[view.row_words[v] + task.word];
                }
            for (U step = 16; step; step >>= 1)
                incoming |= __shfl_xor_sync(0xffffffff, incoming, step);
        }
        __shared__ U masks[4];
        if (!lane)
            masks[warp] = incoming;
        __syncthreads();
        incoming = masks[0] | masks[1] | masks[2] | masks[3];
        __syncthreads(); // Complete shared-mask reads before a skipped task reuses masks.
        U valid = start < n.prefix ? min(32U, n.prefix - start) : 0,
          validmask = valid == 32 ? 0xffffffffU : ((1U << valid) - 1);
        U mask = (FULL || view.changed[task.node]) ? validmask : (incoming & validmask);
        bool bag =
            (FULL || view.changed[task.node]) && start + 31 >= n.prefix && start < n.prefix + n.s;
        if (!mask && !bag)
            continue;
        for (U offset = 0; offset < rows; offset += row_tile) {
            U take = min(row_tile, rows - offset);
            if (mask)
                for (O cell = threadIdx.x; cell < O(n.b) * take; cell += blockDim.x)
                    cross[cell] = view.matrix[n.matrix + O(cell / take) * n.k + n.b +
                                              selected_pos[first + offset + cell % take]];
            __syncthreads();
            for (U row = warp; row < take; row += 4) {
                U pos = selected_pos[first + offset + row], v = view.bag[n.bag + pos],
                  col = start + lane, value = INF;
                bool active =
                    col < n.prefix ? bool(mask & (1U << lane)) : (bag && col <= n.prefix + pos);
                if (active) {
                    if (col >= n.prefix)
                        value = view.matrix[n.matrix + O(n.b + col - n.prefix) * n.k + n.b + pos];
                    else
                        for (U b = 0; b < n.b; ++b) {
                            U bv = view.boundary[n.boundary + b];
                            if (col < view.length[bv])
                                value = min(value, add(view.labels[view.label_offsets[bv] + col],
                                                       cross[O(b) * take + row]));
                        }
                }
                bool delta = false;
                O rw = view.row_words[v];
                if (active) {
                    O cell = view.label_offsets[v] + col;
                    if constexpr (!FULL)
                        if (rw != ~O(0))
                            delta = view.labels[cell] != value;
                    view.labels[cell] = value;
                }
                if constexpr (!FULL) {
                    U changed = __ballot_sync(0xffffffff, delta);
                    if (!lane && rw != ~O(0) && start < view.length[v])
                        view.row_bits[rw + task.word] = changed;
                }
            }
            __syncthreads();
        }
    }
}
struct ForestChange {
    U child;
    long long delta;
};
struct ForestView {
    U core, n, p, levels;
    const U *rank, *root, *depth, *tin, *tout, *up;
    const O *base;
    long long *delta;
};
__device__ void fenwick_add(ForestView f, U at, long long delta) {
    for (O i = O(at) + 1; i <= f.p; i += i & -i)
        atomicAdd((unsigned long long *)(f.delta + i), (unsigned long long)delta);
}
// Apply signed Euler subtree deltas. Fenwick atomics accumulate the entire normalized forest batch.
__global__ void commit_forest(ForestView f, const ForestChange *batch, U count) {
    for (O i = O(blockIdx.x) * blockDim.x + threadIdx.x; i < count;
         i += O(gridDim.x) * blockDim.x) {
        auto c = batch[i];
        fenwick_add(f, f.tin[c.child], c.delta);
        if (f.tout[c.child] < f.p)
            fenwick_add(f, f.tout[c.child], -c.delta);
    }
}
__device__ long long distance(ForestView f, U dense) {
    if (dense < f.core)
        return 0;
    U i = dense - f.core;
    long long d = f.base[i];
    for (O at = O(f.tin[i]) + 1; at; at -= at & -at)
        d += f.delta[at];
    return d;
}
__device__ U ancestor(ForestView f, U v, U level) {
    return v < f.core ? v : f.up[O(level) * f.p + v - f.core];
}
__device__ U forest_lca(ForestView f, U a, U b) {
    U da = a < f.core ? 0 : f.depth[a - f.core], db = b < f.core ? 0 : f.depth[b - f.core];
    if (da < db) {
        U t = a;
        a = b;
        b = t;
        U d = da;
        da = db;
        db = d;
    }
    U diff = da - db;
    for (U l = 0; diff; ++l, diff >>= 1)
        if (diff & 1)
            a = ancestor(f, a, l);
    if (a == b)
        return a;
    for (U l = f.levels; l-- > 0;) {
        U aa = ancestor(f, a, l), bb = ancestor(f, b, l);
        if (aa != bb) {
            a = aa;
            b = bb;
        }
    }
    return ancestor(f, a, 0);
}
// Recovery reads finalized boundary rows for ancestor hubs and a suffix
// snapshot for same-bag hubs. Boundary rows depend only on other boundary rows.
__device__ U core_value(DeviceView view, U v, U j) {
    if (view.label_offsets[v] != ~O(0))
        return view.labels[view.label_offsets[v] + j];
    auto n = view.nodes[view.owner[v]];
    U pos = view.position[v];
    if (j >= n.prefix)
        return view.matrix[n.matrix + O(n.b + j - n.prefix) * n.k + n.b + pos];
    U value = INF;
    for (U q = 0; q < n.b; ++q) {
        U b = view.boundary[n.boundary + q];
        if (j < view.length[b])
            value = min(value, add(view.labels[view.label_offsets[b] + j],
                                   view.matrix[n.matrix + O(q) * n.k + n.b + pos]));
    }
    return value;
}
// Read a completed index and forest metric; output one answer per warp. Scan the full common
// prefix.
__global__ void query(DeviceView view, ForestView f, const graft::Query *input, U *out, O count) {
    U lane = threadIdx.x & 31;
    O warp = (O(blockIdx.x) * blockDim.x + threadIdx.x) / 32,
      stride = O(gridDim.x) * blockDim.x / 32;
    for (O at = warp; at < count; at += stride) {
        auto z = input[at];
        U a = f.rank[z.s], b = f.rank[z.t], ra = a < f.core ? a : f.root[a - f.core],
          rb = b < f.core ? b : f.root[b - f.core];
        long long da = distance(f, a), db = distance(f, b);
        U result = INF;
        if (ra == rb) {
            long long value = da + db - 2 * distance(f, forest_lca(f, a, b));
            result = value >= INF ? INF : U(value);
        } else if (ra < f.core && rb < f.core && da < INF && db < INF) {
            U oa = view.owner[ra], ob = view.owner[rb],
              level = min(view.nodes[oa].depth, view.nodes[ob].depth);
            O diff = view.paths[oa] ^ view.paths[ob];
            if (diff)
                level = min(level, U(__ffsll(diff) - 1));
            while (view.nodes[oa].depth > level)
                oa = view.parent[oa];
            U end = min(min(view.length[ra], view.length[rb]),
                        view.nodes[oa].prefix + view.nodes[oa].s),
              best = INF;
            for (U j = lane; j < end; j += 32)
                best = min(best, add(core_value(view, ra, j), core_value(view, rb, j)));
            for (U step = 16; step; step >>= 1)
                best = min(best, __shfl_down_sync(0xffffffff, best, step));
            result = add(add(U(da), best), U(db));
        }
        if (!lane)
            out[at] = result;
    }
}
struct Allocation {
    std::string name;
    O bytes;
};
struct Timing {
    double wall_us = 0, up_us = 0, global_us = 0, down_us = 0;
};
class GpuEngine {
  public:
    const PrunedIndex &index;
    Graph metric;
    RoadLookup lookup;
    bool P, full;
    DeviceView view{};
    ForestView forest{};
    cudaStream_t stream{};
    std::vector<void *> allocations;
    std::vector<Allocation> ledger;
    O current = 0, peak = 0, maintenance_bytes = 0, row_bit_cells = 0;
    O label_cells = 0, matrix_cells = 0, scratch_cells = 0, words = 0;
    U row_tile = ROW_TILE, query_cap = 1000000;
    std::vector<NodeDescriptor> nodes;
    std::vector<U> shared_bytes, small_stride, up_grid, global_grid, global_nodes, down_grid,
        down_shared;
    std::vector<O> task_offsets;
    std::vector<cudaEvent_t> events;
    std::map<std::tuple<U, U, bool>, cudaGraphExec_t> graphs;
    DownTask *tasks{};
    O *selected_begin{};
    U *selected_pos{};
    Change *batch{};
    ForestChange *forest_batch{};
    graft::Query *qinput{};
    U *qoutput{};
    Timing last;
    template <class T> T *allocate(O n, const std::string &name) {
        T *p = nullptr;
        O bytes = n * sizeof(T);
        if (n) {
            ck(cudaMalloc((void **)&p, bytes), name.c_str());
            allocations.push_back(p);
            current += bytes;
            peak = std::max(peak, current);
        }
        ledger.push_back({name, bytes});
        return p;
    }
    template <class T> T *upload(const std::vector<T> &v, const std::string &name) {
        T *p = allocate<T>(v.size(), name);
        if (!v.empty())
            ck(cudaMemcpy(p, v.data(), v.size() * sizeof(T), cudaMemcpyHostToDevice), name.c_str());
        return p;
    }
    explicit GpuEngine(const PrunedIndex &i, const Hierarchy &h, bool selected, bool recompute,
                       O forced_limit = 0, U tile = ROW_TILE, U policy = 4)
        : index(i), metric(i.graph), lookup(i.graph), P(selected), full(recompute), row_tile(tile) {
        need(tile > 0 && tile <= ROW_TILE, "row grouping capacity");
        cudaDeviceProp prop{};
        ck(cudaGetDeviceProperties(&prop, 0), "properties");
        O limit = forced_limit ? forced_limit : prop.sharedMemPerBlockOptin;
        need(limit <= O(prop.sharedMemPerBlockOptin), "shared threshold exceeds device");
        ck(cudaStreamCreateWithFlags(&stream, cudaStreamNonBlocking), "stream");
        view.N = h.nodes.size();
        view.levels = h.levels;
        view.core_n = i.core.graph.n;
        view.selected = P;
        view.policy = policy;
        std::vector<U> bag, boundary, mapping, base, position(i.core.graph.n), weight, consumer;
        std::vector<O> consumer_offsets{0}, label_offsets(i.core.graph.n, ~O(0)), begin{0};
        std::vector<U> selected_position;
        std::vector<uint8_t> isB(i.core.graph.n);
        for (auto &n : h.nodes)
            for (U v : n.boundary)
                isB[v] = 1;
        for (U v = 0; v < i.core.graph.n; ++v)
            if (!P || isB[v]) {
                label_offsets[v] = label_cells;
                label_cells += i.core.length[v];
            }
        if (P)
            need(label_cells < O(NONE), "P B-slot uint32 capacity");
        need(i.core.offsets.back() < (O(1) << 63), "64-bit total label capacity");
        std::vector<std::array<std::vector<U>, 3>> bydepth(view.levels);
        small_stride.assign(view.levels, 1);
        shared_bytes.assign(view.levels, 0);
        down_shared.assign(view.levels, 0);
        for (U id = 0; id < h.nodes.size(); ++id) {
            auto &src = h.nodes[id];
            NodeDescriptor n{};
            n.s = src.bag.size();
            n.b = src.boundary.size();
            n.k = src.width();
            n.prefix = src.prefix;
            n.depth = i.core.cut_depth[id];
            n.bag = bag.size();
            n.boundary = boundary.size();
            n.matrix = matrix_cells;
            n.words = words;
            matrix_cells += O(n.k) * n.k;
            words += (n.prefix + 31) / 32;
            O payload = O(n.k) * n.k + O(n.s) * (n.s + 1) / 2;
            n.route = payload * 4 > limit ? 2 : n.k <= 32 ? 0 : 1;
            n.scratch = scratch_cells;
            if (n.route == 2)
                scratch_cells += payload;
            bydepth[n.depth][n.route].push_back(id);
            if (n.route == 0)
                small_stride[n.depth] = std::max(small_stride[n.depth], U(payload));
            if (n.route == 1)
                shared_bytes[n.depth] = std::max(shared_bytes[n.depth], U(payload * 4));
            down_shared[n.depth] = std::max(down_shared[n.depth], n.b * row_tile * 4);
            need(down_shared[n.depth] <= O(prop.sharedMemPerBlockOptin),
                 "down row tile exceeds optin");
            bag.insert(bag.end(), src.bag.begin(), src.bag.end());
            boundary.insert(boundary.end(), src.boundary.begin(), src.boundary.end());
            for (U j = 0; j < n.s; ++j) {
                U v = src.bag[j];
                position[v] = j;
                if (!P || isB[v])
                    selected_position.push_back(j);
            }
            begin.push_back(selected_position.size());
            for (U side = 0; side < 2; ++side) {
                n.child[side] = NONE;
                n.mapping[side] = mapping.size();
                mapping.resize(mapping.size() + n.k, NONE);
                if (side < src.child_maps.size()) {
                    auto &m = src.child_maps[side];
                    n.child[side] = m.child;
                    for (U q = 0; q < m.position.size(); ++q)
                        mapping[n.mapping[side] + m.position[q]] = q;
                }
            }
            base.resize(matrix_cells, NONE);
            for (auto e : src.roads)
                base[n.matrix + O(e.a) * n.k + e.b] = base[n.matrix + O(e.b) * n.k + e.a] = e.id;
            nodes.push_back(n);
        }
        for (U v = 0; v < i.core.graph.n; ++v) {
            if (!P || isB[v])
                for (U target : h.consumers[v])
                    if (begin[target + 1] != begin[target])
                        consumer.push_back(target);
            consumer_offsets.push_back(consumer.size());
        }
        std::vector<DownTask> jobs;
        task_offsets.push_back(0);
        for (U d = 0; d < view.levels; ++d) {
            shared_bytes[d] = std::max(shared_bytes[d], small_stride[d] * UP_WARPS * 4);
            need(shared_bytes[d] <= O(prop.sharedMemPerBlockOptin), "shared up capacity");
            up_grid.push_back(std::max(U(1), std::min(U(256), U((bydepth[d][0].size() + 15) / 16 +
                                                                bydepth[d][1].size()))));
            global_grid.push_back(std::max(U(1), std::min(U(256), U(bydepth[d][2].size()))));
            global_nodes.push_back(bydepth[d][2].size());
            for (U id = 0; id < nodes.size(); ++id)
                if (nodes[id].depth == d && begin[id + 1] != begin[id])
                    for (U w = 0; w < std::max(U(1), (nodes[id].prefix + nodes[id].s + 31) / 32);
                         ++w)
                        jobs.push_back({id, w});
            task_offsets.push_back(jobs.size());
            down_grid.push_back(
                U(std::max(O(1), std::min(O(1024), task_offsets[d + 1] - task_offsets[d]))));
        }
        std::vector<O> row_words(i.core.graph.n, ~O(0));
        for (U v = 0; v < i.core.graph.n; ++v)
            if (isB[v]) {
                row_words[v] = row_bit_cells;
                row_bit_cells += (i.core.length[v] + 31) / 32;
            }
        view.row_words = upload(row_words, "B_row_word_offsets64");
        view.row_bit_cells = row_bit_cells;
        view.row_bits = allocate<U>(row_bit_cells, "B_true_column_bits");
        view.nodes = upload(nodes, "GN64");
        view.parent = upload(i.core.cut_parent, "parent");
        view.bag = upload(bag, "bag");
        view.boundary = upload(boundary, "boundary");
        view.length = upload(i.core.length, "length");
        view.owner = upload(i.core.owner, "query_owner");
        view.position = upload(position, "query_bag_position");
        view.paths = upload(i.core.cut_path, "query_cut_path64");
        view.label_offsets = upload(label_offsets, "label_offsets64");
        view.road_owner = upload(h.road_owner, "road_owner");
        view.base = upload(base, "base_road");
        view.mapping = upload(mapping, "mapping");
        for (U route = 0; route < 3; ++route) {
            std::vector<O> offsets{0};
            std::vector<U> ids;
            for (U d = 0; d < view.levels; ++d) {
                ids.insert(ids.end(), bydepth[d][route].begin(), bydepth[d][route].end());
                offsets.push_back(ids.size());
            }
            view.offsets[route] = upload(offsets, "up_offsets64_" + std::to_string(route));
            view.static_ids[route] = upload(ids, "up_static_" + std::to_string(route));
            view.queues[route] = allocate<U>(ids.size(), "up_queue_" + std::to_string(route));
            view.counts[route] = allocate<U>(view.levels, "up_counts_" + std::to_string(route));
        }
        view.consumer_offsets = upload(consumer_offsets, "consumer_offsets64");
        view.consumers = upload(consumer, "consumers");
        view.dirty = allocate<U>(view.N, "dirty");
        view.changed = allocate<U>(view.N, "changed");
        view.bits = allocate<U>(words, "column_bits");
        for (auto &e : i.core.graph.roads)
            weight.push_back(e.w);
        view.roads = upload(weight, "core_road_weights");
        view.matrix = allocate<U>(matrix_cells, "M");
        view.scratch = allocate<U>(scratch_cells, "global_schur_workspace");
        view.labels = allocate<U>(label_cells, P ? "B_labels_only" : "all_labels64");
        selected_begin = upload(begin, "selected_begin64");
        selected_pos = upload(selected_position, "selected_positions");
        tasks = upload(jobs, "down_tasks");
        batch = allocate<Change>(i.core.graph.roads.size(), "core_batch_capacity");
        forest_batch = allocate<ForestChange>(i.peeled_count(), "forest_batch_capacity");
        forest.core = i.core.graph.n;
        forest.n = i.graph.n;
        forest.p = i.peeled_count();
        forest.levels = i.levels;
        forest.rank = upload(i.rank, "forest_rank");
        forest.root = upload(i.root, "forest_root");
        forest.depth = upload(i.depth, "forest_depth");
        forest.tin = upload(i.tin, "forest_tin");
        forest.tout = upload(i.tout, "forest_tout");
        forest.up = upload(i.up, "forest_up");
        forest.base = upload(i.root_distance, "forest_root_distance64");
        forest.delta = allocate<long long>(O(forest.p) + 1, "forest_Fenwick64");
        ck(cudaMemset(forest.delta, 0, (O(forest.p) + 1) * 8), "zero forest deltas");
        maintenance_bytes = current;
        qinput = allocate<graft::Query>(query_cap, "query_input");
        qoutput = allocate<U>(query_cap, "query_output");
        O shared = *std::max_element(shared_bytes.begin(), shared_bytes.end());
        ck(cudaFuncSetAttribute(up_shared<true>, cudaFuncAttributeMaxDynamicSharedMemorySize,
                                shared),
           "full shared optin");
        ck(cudaFuncSetAttribute(up_shared<false>, cudaFuncAttributeMaxDynamicSharedMemorySize,
                                shared),
           "incremental shared optin");
        U ds = *std::max_element(down_shared.begin(), down_shared.end());
        if (ds > 49152) {
            ck(cudaFuncSetAttribute(down<true>, cudaFuncAttributeMaxDynamicSharedMemorySize, ds),
               "full down optin");
            ck(cudaFuncSetAttribute(down<false>, cudaFuncAttributeMaxDynamicSharedMemorySize, ds),
               "incremental down optin");
        }
        for (U j = 0; j < 3 * view.levels + 3; ++j) {
            cudaEvent_t e;
            ck(cudaEventCreate(&e), "event");
            events.push_back(e);
        }
        ck(cudaStreamSynchronize(stream), "construction complete");
    }
    ~GpuEngine() {
        for (auto &[key, g] : graphs)
            cudaGraphExecDestroy(g);
        for (auto e : events)
            cudaEventDestroy(e);
        if (stream)
            cudaStreamDestroy(stream);
        for (void *p : allocations)
            cudaFree(p);
    }
    void event(U i) {
        ck(cudaEventRecordWithFlags(events[i], stream, cudaEventRecordExternal), "event record");
    }
    template <bool FULL> void emit(U c, U f) {
        event(0);
        ck(cudaMemsetAsync(view.dirty, 0, O(view.N) * 4, stream), "dirty clear");
        ck(cudaMemsetAsync(view.changed, 0, O(view.N) * 4, stream), "changed clear");
        if (words)
            ck(cudaMemsetAsync(view.bits, 0, words * 4, stream), "columns clear");
        if (row_bit_cells)
            ck(cudaMemsetAsync(view.row_bits, 0, row_bit_cells * 4, stream), "row truth clear");
        for (U r = 0; r < 3; ++r)
            ck(cudaMemsetAsync(view.counts[r], 0, view.levels * 4, stream), "queue counts clear");
        if constexpr (FULL) {
            ck(cudaMemsetAsync(view.matrix, 0xa5, matrix_cells * 4, stream), "poison M");
            ck(cudaMemsetAsync(view.labels, 0xa5, label_cells * 4, stream), "poison labels");
        }
        if (c)
            commit_core<<<(c + 255) / 256, 256, 0, stream>>>(view, batch, c, FULL);
        if (f)
            commit_forest<<<(f + 255) / 256, 256, 0, stream>>>(forest, forest_batch, f);
        event(1);
        for (U step = 0; step < view.levels; ++step) {
            U d = view.levels - 1 - step;
            up_shared<FULL>
                <<<up_grid[d], UP_THREADS, shared_bytes[d], stream>>>(view, d, small_stride[d]);
            event(2 + step * 2);
            if (global_nodes[d])
                up_global<FULL><<<global_grid[d], 256, 0, stream>>>(view, d);
            event(3 + step * 2);
        }
        for (U d = 0; d < view.levels; ++d) {
            if constexpr (FULL)
                down<FULL><<<down_grid[d], DOWN_THREADS, down_shared[d], stream>>>(
                    view, tasks, task_offsets[d], task_offsets[d + 1], selected_begin, selected_pos,
                    row_tile);
            else if (view.policy == 4)
                down_pull<FULL><<<down_grid[d], DOWN_THREADS, down_shared[d], stream>>>(
                    view, tasks, task_offsets[d], task_offsets[d + 1], selected_begin, selected_pos,
                    row_tile);
            else
                down<FULL><<<down_grid[d], DOWN_THREADS, down_shared[d], stream>>>(
                    view, tasks, task_offsets[d], task_offsets[d + 1], selected_begin, selected_pos,
                    row_tile);
            event(2 + 2 * view.levels + d);
        }
    }
    template <bool FULL> void run(U c, U f) {
        auto key = std::tuple{c, f, FULL};
        auto it = graphs.find(key);
        if (it == graphs.end()) {
            cudaGraph_t g;
            cudaGraphExec_t exec;
            ck(cudaStreamBeginCapture(stream, cudaStreamCaptureModeThreadLocal), "capture");
            emit<FULL>(c, f);
            ck(cudaStreamEndCapture(stream, &g), "end capture");
            ck(cudaGraphInstantiate(&exec, g, 0), "instantiate");
            cudaGraphDestroy(g);
            it = graphs.emplace(key, exec).first;
        }
        ck(cudaGraphLaunch(it->second, stream), "graph replay");
        ck(cudaGetLastError(), "kernels");
        ck(cudaStreamSynchronize(stream), "maintenance complete");
        auto dt = [&](U a, U b) {
            float ms;
            ck(cudaEventElapsedTime(&ms, events[a], events[b]), "event elapsed");
            return 1000. * ms;
        };
        last.up_us = last.global_us = last.down_us = 0;
        for (U step = 0; step < view.levels; ++step) {
            last.up_us += dt(1 + 2 * step, 3 + 2 * step);
            if (global_nodes[view.levels - 1 - step])
                last.global_us += dt(2 + 2 * step, 3 + 2 * step);
        }
        last.down_us = dt(1 + 2 * view.levels, 1 + 3 * view.levels);
    }
    void initialize() {
        run<true>(0, 0);
    }
    void update(const std::vector<RoadUpdate> &raw) {
        auto start = Clock::now();
        auto changes = lookup.normalize(metric, raw);
        std::vector<Change> core;
        std::vector<ForestChange> f;
        for (auto c : changes) {
            U target = index.road_target[c.road];
            if (target < index.core.graph.roads.size())
                core.push_back({target, c.old_w, c.new_w});
            else
                f.push_back(
                    {target - U(index.core.graph.roads.size()), (long long)c.new_w - c.old_w});
        }
        if (core.size())
            ck(cudaMemcpyAsync(batch, core.data(), core.size() * sizeof(Change),
                               cudaMemcpyHostToDevice, stream),
               "upload core changes");
        if (f.size())
            ck(cudaMemcpyAsync(forest_batch, f.data(), f.size() * sizeof(ForestChange),
                               cudaMemcpyHostToDevice, stream),
               "upload forest changes");
        if (full)
            run<true>(core.size(), f.size());
        else
            run<false>(core.size(), f.size());
        for (auto c : changes)
            metric.set(c);
        last.wall_us = micros(start);
    }
    std::vector<U> query_batch(const std::vector<graft::Query> &q) {
        need(q.size() <= query_cap, "query capacity");
        std::vector<U> answer(q.size());
        if (!q.empty()) {
            ck(cudaMemcpyAsync(qinput, q.data(), q.size() * sizeof(graft::Query),
                               cudaMemcpyHostToDevice, stream),
               "query upload");
            query<<<std::min(O(4096), (q.size() + 3) / 4), 128, 0, stream>>>(view, forest, qinput,
                                                                             qoutput, q.size());
            ck(cudaMemcpyAsync(answer.data(), qoutput, q.size() * 4, cudaMemcpyDeviceToHost,
                               stream),
               "query download");
            ck(cudaStreamSynchronize(stream), "query complete");
        }
        return answer;
    }
};
} // namespace graft::gpu_detail
