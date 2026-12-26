#pragma once
#include "../core/base.hpp"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <vector>

#if defined(__unix__) || defined(__APPLE__)
#include <sys/mman.h>
#include <unistd.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#ifndef MAP_FAILED
#define MAP_FAILED ((void*)(intptr_t)-1)
#endif

namespace Geemeth {

struct alignas(64) BytecodeLine {
    uint64_t operands[5];
    uint32_t line_id;
    uint32_t next_line_a;
    uint32_t next_line_b;
    uint16_t dep_count;
    uint8_t  op_count;
    uint8_t  flags;
    uint8_t  opcodes[4];
    uint8_t  _pad[4];
};
static_assert(sizeof(BytecodeLine) == 64);

using JITFunc = int64_t (*)(int64_t* ctx);

struct FunctionUnit {
    std::vector<BytecodeLine> lines;
    std::vector<std::string>  warnings;
};

class DualMappedArena {
public:
    uint8_t* rw_ptr{nullptr};
    uint8_t* rx_ptr{nullptr};
    size_t   capacity{0};
    std::atomic<size_t> alloc_cursor{0};

    explicit DualMappedArena(size_t size = 16 * 1024 * 1024) : capacity(size) {
#if defined(__linux__)
        int fd = memfd_create("geemeth_jit", 0);
        if (fd != -1) {
            if (ftruncate(fd, size) == 0) {
                rw_ptr = static_cast<uint8_t*>(mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0));
                rx_ptr = static_cast<uint8_t*>(mmap(nullptr, size, PROT_READ | PROT_EXEC, MAP_SHARED, fd, 0));
            }
            close(fd);
        }
#elif defined(_WIN32)
        HANDLE hMap = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_EXECUTE_READWRITE, 0, static_cast<DWORD>(size), nullptr);
        if (hMap) {
            rw_ptr = static_cast<uint8_t*>(MapViewOfFile(hMap, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, size));
            rx_ptr = static_cast<uint8_t*>(MapViewOfFile(hMap, FILE_MAP_READ | FILE_MAP_EXECUTE, 0, 0, size));
            CloseHandle(hMap);
        }
#endif
        if (!rw_ptr || !rx_ptr || rw_ptr == MAP_FAILED || rx_ptr == MAP_FAILED) {
#if defined(_WIN32)
            rw_ptr = static_cast<uint8_t*>(VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
#else
            rw_ptr = static_cast<uint8_t*>(mmap(nullptr, size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
#endif
            rx_ptr = rw_ptr;
        }
    }
    ~DualMappedArena() {
#if defined(_WIN32)
        if (rw_ptr && rw_ptr != rx_ptr) UnmapViewOfFile(rw_ptr);
        if (rx_ptr && rx_ptr != rw_ptr) UnmapViewOfFile(rx_ptr);
        else if (rw_ptr == rx_ptr && rw_ptr) VirtualFree(rw_ptr, 0, MEM_RELEASE);
#elif defined(__unix__) || defined(__APPLE__)
        if (rw_ptr && rw_ptr != rx_ptr) munmap(rw_ptr, capacity);
        if (rx_ptr) munmap(rx_ptr, capacity);
#endif
    }
    size_t allocate(size_t sz) noexcept {
        size_t off = alloc_cursor.fetch_add((sz + 15) & ~15ULL, std::memory_order_relaxed);
        return (off + sz <= capacity) ? off : 0;
    }
};

class WorkerPool {
    static constexpr size_t STACK_WORDS = 8192;
    std::vector<std::thread> threads;
    std::vector<int64_t*>    thread_stacks;
    std::vector<int64_t>     per_thread_reds;
    std::mutex               mtx;
    std::condition_variable  cv;
    std::once_flag           init_flag;
    uint64_t                 epoch{0};
    bool                     stop_all{false};
    std::atomic<bool>        active{false};
    std::atomic<size_t>      workers_done{0};

    JITFunc               job_fn{nullptr};
    std::atomic<int64_t>  job_next{0};
    int64_t               job_stop{0}, job_grain{512}, job_num_caps{0}, job_num_reds{0};
    const int64_t*        job_caps{nullptr};
    uint64_t              job_float_mask{0};

    void ensure_started() {
        std::call_once(init_flag, [this]() {
            unsigned hw = std::thread::hardware_concurrency();
            size_t total = (hw > 1) ? std::min<size_t>(hw, 32) : 1;
            thread_stacks.resize(total);
            for (size_t i = 0; i < total; ++i) thread_stacks[i] = new int64_t[STACK_WORDS]();
            per_thread_reds.resize(total * 32, 0);
            for (size_t i = 1; i < total; ++i) {
                threads.emplace_back([this, i]() {
                    uint64_t seen = 0;
                    while (true) {
                        { std::unique_lock<std::mutex> lk(mtx); cv.wait(lk, [&]() { return stop_all || epoch != seen; }); if (stop_all) return; seen = epoch; }
                        run_grains(i);
                        workers_done.fetch_add(1, std::memory_order_release);
                    }
                });
            }
        });
    }

    void run_grains(size_t tid) noexcept {
        int64_t* wctx = thread_stacks[tid];
        if (job_num_caps > 0) std::memcpy(&wctx[2], job_caps, static_cast<size_t>(job_num_caps) * 8);
        int64_t local_acc[32] = {};
        while (true) {
            int64_t s = job_next.fetch_add(job_grain, std::memory_order_relaxed);
            if (s >= job_stop) break;
            wctx[0] = s; wctx[1] = std::min(s + job_grain, job_stop);
            job_fn(wctx);
            for (int64_t r = 0; r < job_num_reds; ++r) {
                if ((job_float_mask >> r) & 1ULL) {
                    double cur_d = std::bit_cast<double>(local_acc[r]) + std::bit_cast<double>(wctx[2 + job_num_caps + r]);
                    local_acc[r] = std::bit_cast<int64_t>(cur_d);
                } else local_acc[r] += wctx[2 + job_num_caps + r];
            }
        }
        if (job_num_reds > 0) std::memcpy(&per_thread_reds[tid * 32], local_acc, static_cast<size_t>(job_num_reds) * 8);
    }

public:
    WorkerPool() = default;
    ~WorkerPool() {
        if (!thread_stacks.empty()) {
            { std::lock_guard<std::mutex> lk(mtx); stop_all = true; ++epoch; }
            cv.notify_all();
            for (auto& th : threads) if (th.joinable()) th.join();
            for (int64_t* p : thread_stacks) delete[] p;
        }
    }

    void parallel_for(int64_t* desc) noexcept {
        int64_t start = desc[0], stop = desc[1], num_caps = desc[3], num_reds = desc[4];
        auto* fn_slot = reinterpret_cast<std::atomic<JITFunc>*>(desc[2]);
        uint64_t fmask = static_cast<uint64_t>(desc[5]);
        const int64_t* caps = &desc[6];
        int64_t* red_out = &desc[6 + num_caps];
        for (int64_t r = 0; r < num_reds; ++r) red_out[r] = 0;
        if (stop <= start) return;

        JITFunc fn = fn_slot->load(std::memory_order_acquire);
        while (!fn) { cpu_pause(); fn = fn_slot->load(std::memory_order_acquire); }

        int64_t total = stop - start;
        if (total < 16384 || active.exchange(true, std::memory_order_acquire)) {
            alignas(64) int64_t seq[256];
            seq[0] = start; seq[1] = stop;
            if (num_caps > 0) std::memcpy(&seq[2], caps, static_cast<size_t>(num_caps) * 8);
            fn(seq);
            if (num_reds > 0) std::memcpy(red_out, &seq[2 + num_caps], static_cast<size_t>(num_reds) * 8);
            return;
        }
        ensure_started();
        if (threads.empty()) {
            alignas(64) int64_t seq[256];
            seq[0] = start; seq[1] = stop;
            if (num_caps > 0) std::memcpy(&seq[2], caps, static_cast<size_t>(num_caps) * 8);
            fn(seq);
            if (num_reds > 0) std::memcpy(red_out, &seq[2 + num_caps], static_cast<size_t>(num_reds) * 8);
            active.store(false, std::memory_order_release);
            return;
        }
        job_fn = fn; job_stop = stop; job_caps = caps; job_num_caps = num_caps; job_num_reds = num_reds; job_float_mask = fmask;
        size_t n_all = threads.size() + 1;
        job_grain = std::clamp<int64_t>(total / static_cast<int64_t>(n_all * 32), 512, 65536);
        job_next.store(start, std::memory_order_relaxed);
        workers_done.store(0, std::memory_order_relaxed);
        { std::lock_guard<std::mutex> lk(mtx); ++epoch; }
        cv.notify_all();
        run_grains(0);
        while (workers_done.load(std::memory_order_acquire) < threads.size()) cpu_pause();
        for (size_t t = 0; t < n_all; ++t) {
            const int64_t* ta = &per_thread_reds[t * 32];
            for (int64_t r = 0; r < num_reds; ++r) {
                if ((fmask >> r) & 1ULL) red_out[r] = std::bit_cast<int64_t>(std::bit_cast<double>(red_out[r]) + std::bit_cast<double>(ta[r]));
                else red_out[r] += ta[r];
            }
        }
        active.store(false, std::memory_order_release);
    }
};

inline WorkerPool*& active_worker_pool() noexcept { static WorkerPool* p = nullptr; return p; }
extern "C" inline void gsl_bridge_pfor(int64_t* desc) noexcept {
    if (active_worker_pool()) active_worker_pool()->parallel_for(desc);
}

} // namespace Geemeth