#pragma once
#include "stencils_table.hpp"
#include "runtime_io.hpp"
#include "runtime_ir.hpp"
#include "runtime_arena.hpp"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

#if defined(__unix__) || defined(__APPLE__)
#include <pthread.h>
#endif

namespace Geemeth {

class WorkerPool {
    std::vector<std::thread>          threads;
    std::vector<std::vector<int64_t>> thread_stacks;
    std::vector<int64_t>              per_thread_reds;

    std::mutex              mtx;
    std::condition_variable cv;
    uint64_t                epoch{0};
    bool                    stop_all{false};
    std::atomic<bool>       active{false};
    std::atomic<size_t>     workers_done{0};

    JITFunc               job_fn{nullptr};
    std::atomic<int64_t>  job_next{0};
    int64_t               job_stop{0};
    int64_t               job_grain{512};
    const int64_t*        job_caps{nullptr};
    int64_t               job_num_caps{0};
    int64_t               job_num_reds{0};
    uint64_t              job_float_mask{0};

    void run_grains(size_t tid) noexcept {
        int64_t* wctx = thread_stacks[tid].data();
        if (job_num_caps > 0) {
            std::memcpy(&wctx[2], job_caps, static_cast<size_t>(job_num_caps) * sizeof(int64_t));
        }

        int64_t local_acc[32] = {};
        while (true) {
            int64_t s = job_next.fetch_add(job_grain, std::memory_order_relaxed);
            if (s >= job_stop) break;
            int64_t e = std::min(s + job_grain, job_stop);
            wctx[0] = s;
            wctx[1] = e;
            job_fn(wctx);
            for (int64_t r = 0; r < job_num_reds; ++r) {
                if ((job_float_mask >> r) & 1ULL) {
                    double cur_d, add_d;
                    std::memcpy(&cur_d, &local_acc[r], 8);
                    std::memcpy(&add_d, &wctx[2 + job_num_caps + r], 8);
                    cur_d += add_d;
                    std::memcpy(&local_acc[r], &cur_d, 8);
                } else {
                    local_acc[r] += wctx[2 + job_num_caps + r];
                }
            }
        }
        std::memcpy(&per_thread_reds[tid * 32], local_acc, static_cast<size_t>(job_num_reds) * sizeof(int64_t));
    }

public:
    WorkerPool() {
        unsigned hw = std::thread::hardware_concurrency();
        size_t total_threads = (hw > 1) ? std::min<size_t>(hw, 32) : 1;
        size_t bg = total_threads - 1;
        thread_stacks.resize(total_threads, std::vector<int64_t>(8192, 0));
        per_thread_reds.resize(total_threads * 32, 0);

        for (size_t i = 0; i < bg; ++i) {
            size_t tid = i + 1;
            threads.emplace_back([this, tid]() {
                uint64_t seen_epoch = 0;
                while (true) {
                    {
                        std::unique_lock<std::mutex> lk(mtx);
                        cv.wait(lk, [&]() { return stop_all || epoch != seen_epoch; });
                        if (stop_all) return;
                        seen_epoch = epoch;
                    }
                    run_grains(tid);
                    workers_done.fetch_add(1, std::memory_order_release);
                }
            });
        }
    }

    ~WorkerPool() {
        {
            std::lock_guard<std::mutex> lk(mtx);
            stop_all = true;
            ++epoch;
        }
        cv.notify_all();
        for (auto& th : threads) if (th.joinable()) th.join();
    }

    void parallel_for(int64_t* desc) noexcept {
        int64_t start          = desc[0];
        int64_t stop           = desc[1];
        auto*   fn_slot        = reinterpret_cast<std::atomic<JITFunc>*>(desc[2]);
        int64_t num_caps       = desc[3];
        int64_t num_reds       = desc[4];
        uint64_t float_mask    = static_cast<uint64_t>(desc[5]);
        const int64_t* caps    = &desc[6];
        int64_t* red_out       = &desc[6 + num_caps];

        for (int64_t r = 0; r < num_reds; ++r) red_out[r] = 0;
        if (stop <= start) return;

        JITFunc fn = fn_slot->load(std::memory_order_acquire);
        while (!fn) {
            cpu_pause();
            fn = fn_slot->load(std::memory_order_acquire);
        }

        int64_t total = stop - start;
        if (total < 4096 || threads.empty() || active.exchange(true, std::memory_order_acquire)) {
            alignas(64) int64_t seq_ctx[4096];
            seq_ctx[0] = start;
            seq_ctx[1] = stop;
            if (num_caps > 0) {
                std::memcpy(&seq_ctx[2], caps, static_cast<size_t>(num_caps) * sizeof(int64_t));
            }
            fn(seq_ctx);
            if (num_reds > 0) {
                std::memcpy(red_out, &seq_ctx[2 + num_caps], static_cast<size_t>(num_reds) * sizeof(int64_t));
            }
            return;
        }

        job_fn         = fn;
        job_stop       = stop;
        job_caps       = caps;
        job_num_caps   = num_caps;
        job_num_reds   = num_reds;
        job_float_mask = float_mask;
        size_t n_all   = threads.size() + 1;
        job_grain      = std::clamp<int64_t>(total / static_cast<int64_t>(n_all * 32), 256, 65536);
        job_next.store(start, std::memory_order_relaxed);
        workers_done.store(0, std::memory_order_relaxed);

        {
            std::lock_guard<std::mutex> lk(mtx);
            ++epoch;
        }
        cv.notify_all();

        run_grains(0);
        while (workers_done.load(std::memory_order_acquire) < threads.size()) {
            cpu_pause();
        }

        for (size_t t = 0; t < n_all; ++t) {
            const int64_t* t_acc = &per_thread_reds[t * 32];
            for (int64_t r = 0; r < num_reds; ++r) {
                if ((float_mask >> r) & 1ULL) {
                    double cur_d, add_d;
                    std::memcpy(&cur_d, &red_out[r], 8);
                    std::memcpy(&add_d, &t_acc[r], 8);
                    cur_d += add_d;
                    std::memcpy(&red_out[r], &cur_d, 8);
                } else {
                    red_out[r] += t_acc[r];
                }
            }
        }
        active.store(false, std::memory_order_release);
    }
};

inline WorkerPool*& active_worker_pool() noexcept {
    static WorkerPool* pool = nullptr;
    return pool;
}

extern "C" inline void gsl_bridge_pfor(int64_t* desc) noexcept {
    if (active_worker_pool()) active_worker_pool()->parallel_for(desc);
}

class ExecutionEngine {
public:
    DualMappedArena                  arena;
    std::deque<std::atomic<JITFunc>> fn_table;
    std::atomic<size_t>              next_job{0};
    std::thread                      jit_threads[2];
    WorkerPool                       pool;

    explicit ExecutionEngine(size_t initial_funcs = 1) {
        for (size_t i = 0; i < initial_funcs; ++i) fn_table.emplace_back(nullptr);
        active_worker_pool() = &pool;
    }

    ~ExecutionEngine() {
        for (auto& th : jit_threads) if (th.joinable()) th.join();
        if (active_worker_pool() == &pool) active_worker_pool() = nullptr;
    }

    uint64_t ensure_fn_slot(size_t idx) {
        while (fn_table.size() <= idx) fn_table.emplace_back(nullptr);
        return reinterpret_cast<uint64_t>(&fn_table[idx]);
    }

    JITFunc patch_function(const FunctionUnit& fn) noexcept {
        for (const auto& w : fn.warnings) emit_warning(w.c_str());

        const auto& program = fn.lines;
        struct JumpReloc { size_t patch_offset; size_t target_line; };
        struct OOBStub   { bool is_set; size_t jae_patch_off; size_t resume_off; };
        struct Div0Stub  { size_t jz_patch_off; size_t resume_off; };
        thread_local std::vector<size_t>    line_offsets;
        thread_local std::vector<JumpReloc> pending_jumps;
        thread_local std::vector<OOBStub>   oob_stubs;
        thread_local std::vector<Div0Stub>  div0_stubs;
        line_offsets.assign(program.size() + 1, 0);
        pending_jumps.clear();
        oob_stubs.clear();
        div0_stubs.clear();

        uint8_t k = 0;
        bool has_calls = false;
        bool uses_xmm  = false;
        size_t body_size = 0;
        size_t num_chk   = 0;
        size_t num_div   = 0;

        for (const auto& line : program) {
            for (int i = 0; i < line.op_count; ++i) {
                uint8_t op = line.opcodes[i];
                const StencilEntry& st = STENCIL_TABLE[op];
                body_size += st.length;

                if (op == OP_CALL || op == OP_INPUT_I64 || op == OP_PRINT_I64 ||
                    op == OP_PRINT_STR || op == OP_CALL_VOID || op == OP_CALL_I64_1 ||
                    op == OP_CALL_I64_2 || op == OP_CALL_I64_3 ||
                    op == OP_ARR_GET_CHK || op == OP_ARR_SET_CHK ||
                    op == OP_DIV_RR || op == OP_MOD_RR) {
                    has_calls = true;
                }
                if (op == OP_ARR_GET_CHK || op == OP_ARR_SET_CHK) ++num_chk;
                if (op == OP_DIV_RR || op == OP_MOD_RR) ++num_div;
                if (op >= OP_XMOV_RR && op <= OP_XRET_VAL) {
                    uses_xmm = true;
                    continue;
                }
                for (int r = 0; r < st.reloc_count; ++r) {
                    const auto& reloc = st.relocs[r];
                    if (reloc.kind == PATCH_REX_R || reloc.kind == PATCH_REX_B || reloc.kind == PATCH_REX_X ||
                        reloc.kind == PATCH_MODRM_REG || reloc.kind == PATCH_MODRM_RM ||
                        reloc.kind == PATCH_SIB_INDEX || reloc.kind == PATCH_SIB_BASE ||
                        reloc.kind == PATCH_OP_ADD_REG) {
                        uint64_t reg = line.operands[reloc.operand_idx];
                        if (reg == 12 && k < 1) k = 1;
                        else if (reg == 13 && k < 2) k = 2;
                        else if (reg == 14 && k < 3) k = 3;
                        else if (reg == 15 && k < 4) k = 4;
                        else if (reg == 5  && k < 5) k = 5;
                        else if (reg == 6  && k < 6) k = 6;
                        else if (reg == 7  && k < 7) k = 7;
                    }
                }
            }
        }

        const uint8_t* pro_bytes = uses_xmm ? S_PROLOGUE_XMM : PROLOGUE_TABLE[has_calls ? 1 : 0][k].bytes;
        size_t         pro_len   = uses_xmm ? sizeof(S_PROLOGUE_XMM) : PROLOGUE_TABLE[has_calls ? 1 : 0][k].length;
        const uint8_t* epi_bytes = uses_xmm ? S_EPILOGUE_XMM : EPILOGUE_TABLE[has_calls ? 1 : 0][k].bytes;
        size_t         epi_len   = uses_xmm ? sizeof(S_EPILOGUE_XMM) : EPILOGUE_TABLE[has_calls ? 1 : 0][k].length;

        size_t total_size = pro_len + body_size + epi_len + 8 + num_chk * 64 + num_div * 48;
        size_t arena_off = arena.allocate(total_size);
        uint8_t* write_head = arena.rw_ptr + arena_off;
        size_t write_offset = 0;

        std::memcpy(write_head + write_offset, pro_bytes, pro_len);
        write_offset += pro_len;

        for (size_t l_idx = 0; l_idx < program.size(); ++l_idx) {
            line_offsets[l_idx] = write_offset;
            const auto& line = program[l_idx];

            uint8_t operand_cursor = 0;
            for (int i = 0; i < line.op_count; ++i) {
                uint8_t op = line.opcodes[i];
                const StencilEntry& st = STENCIL_TABLE[op];
                std::memcpy(write_head + write_offset, st.bytes, st.length);

                for (int r = 0; r < st.reloc_count; ++r) {
                    const auto& reloc = st.relocs[r];
                    uint8_t* patch_site = write_head + write_offset + reloc.code_offset;
                    uint64_t val = line.operands[operand_cursor + reloc.operand_idx];

                    switch (reloc.kind) {
                    case PATCH_REX_R:          patch_site[0] |= static_cast<uint8_t>(((val >> 3) & 1) << 2); break;
                    case PATCH_REX_X:          patch_site[0] |= static_cast<uint8_t>(((val >> 3) & 1) << 1); break;
                    case PATCH_REX_B:          patch_site[0] |= static_cast<uint8_t>((val >> 3) & 1); break;
                    case PATCH_MODRM_REG:      patch_site[0] |= static_cast<uint8_t>((val & 7) << 3); break;
                    case PATCH_MODRM_RM:       patch_site[0] |= static_cast<uint8_t>(val & 7); break;
                    case PATCH_SIB_INDEX:      patch_site[0] |= static_cast<uint8_t>((val & 7) << 3); break;
                    case PATCH_SIB_BASE:       patch_site[0] |= static_cast<uint8_t>(val & 7); break;
                    case PATCH_OP_ADD_REG:     patch_site[0] = static_cast<uint8_t>(patch_site[0] + (val & 7)); break;
                    case PATCH_IMM8:           patch_site[0] = static_cast<uint8_t>(val); break;
                    case PATCH_IMM32: {
                        int32_t v32 = static_cast<int32_t>(val);
                        std::memcpy(patch_site, &v32, sizeof(v32));
                        break;
                    }
                    case PATCH_IMM64:          std::memcpy(patch_site, &val, sizeof(val)); break;
                    case PATCH_DISP32_CTX: {
                        int32_t disp = static_cast<int32_t>(val * 8);
                        std::memcpy(patch_site, &disp, sizeof(disp));
                        break;
                    }
                    case PATCH_META_BYTE0:     patch_site[0] = static_cast<uint8_t>(val & 0xFF); break;
                    case PATCH_META_BYTE1:     patch_site[0] = static_cast<uint8_t>((val >> 8) & 0xFF); break;
                    case PATCH_META_DISP32_HI: {
                        int32_t disp = static_cast<int32_t>((val >> 16) & 0xFFFF) * 8;
                        std::memcpy(patch_site, &disp, sizeof(disp));
                        break;
                    }
                    case PATCH_REL32_JMP:
                        pending_jumps.push_back({ write_offset + reloc.code_offset, static_cast<size_t>(val) });
                        break;
                    default: break;
                    }
                }
                if (op == OP_RET_VAL) {
                    pending_jumps.push_back({ write_offset + 4, program.size() });
                } else if (op == OP_RET_VOID) {
                    pending_jumps.push_back({ write_offset + 3, program.size() });
                } else if (op == OP_XRET_VAL) {
                    pending_jumps.push_back({ write_offset + 6, program.size() });
                } else if (op == OP_ARR_GET_CHK) {
                    oob_stubs.push_back({ false, write_offset + 11, write_offset + 23 });
                } else if (op == OP_ARR_SET_CHK) {
                    oob_stubs.push_back({ true, write_offset + 13, write_offset + 26 });
                } else if (op == OP_DIV_RR || op == OP_MOD_RR) {
                    div0_stubs.push_back({ write_offset + 5, write_offset + 36 });
                }
                operand_cursor += st.reloc_count;
                write_offset += st.length;
            }
        }

        write_head[write_offset++] = 0x31;
        write_head[write_offset++] = 0xC0;
        line_offsets[program.size()] = write_offset;
        std::memcpy(write_head + write_offset, epi_bytes, epi_len);
        write_offset += epi_len;

        // Out-of-line cold OOB stubs
        for (const auto& s : oob_stubs) {
            size_t stub_start = write_offset;
            int32_t jae_rel = static_cast<int32_t>(stub_start) - static_cast<int32_t>(s.jae_patch_off + 4);
            std::memcpy(write_head + s.jae_patch_off, &jae_rel, sizeof(jae_rel));

            if (!s.is_set) {
                uint64_t fn_addr = reinterpret_cast<uint64_t>(&gsl_bridge_arr_oob_get);
#if defined(_WIN32)
                static const uint8_t C_GET[] = {
                    0x41,0x50,0x41,0x51,0x41,0x52,0x41,0x53,
                    0x48,0x89,0xC1,
                    0x48,0xB8, 0,0,0,0,0,0,0,0,
                    0x48,0x83,0xEC,0x20, 0xFF,0xD0, 0x48,0x83,0xC4,0x20,
                    0x41,0x5B,0x41,0x5A,0x41,0x59,0x41,0x58,
                    0xE9, 0,0,0,0
                };
                std::memcpy(write_head + write_offset, C_GET, sizeof(C_GET));
                std::memcpy(write_head + write_offset + 13, &fn_addr, 8);
                size_t jmp_off = write_offset + sizeof(C_GET) - 4;
                int32_t ret_rel = static_cast<int32_t>(s.resume_off) - static_cast<int32_t>(jmp_off + 4);
                std::memcpy(write_head + jmp_off, &ret_rel, 4);
                write_offset += sizeof(C_GET);
#else
                static const uint8_t C_GET[] = {
                    0x56,0x57,0x41,0x50,0x41,0x51,0x41,0x52,0x41,0x53,
                    0x48,0x89,0xC7, 0x48,0x89,0xD6,
                    0x48,0xB8, 0,0,0,0,0,0,0,0,
                    0xFF,0xD0,
                    0x41,0x5B,0x41,0x5A,0x41,0x59,0x41,0x58,0x5F,0x5E,
                    0xE9, 0,0,0,0
                };
                std::memcpy(write_head + write_offset, C_GET, sizeof(C_GET));
                std::memcpy(write_head + write_offset + 18, &fn_addr, 8);
                size_t jmp_off = write_offset + sizeof(C_GET) - 4;
                int32_t ret_rel = static_cast<int32_t>(s.resume_off) - static_cast<int32_t>(jmp_off + 4);
                std::memcpy(write_head + jmp_off, &ret_rel, 4);
                write_offset += sizeof(C_GET);
#endif
            } else {
                uint64_t fn_addr = reinterpret_cast<uint64_t>(&gsl_bridge_arr_oob_set);
#if defined(_WIN32)
                static const uint8_t C_SET[] = {
                    0x41,0x50,0x41,0x51,0x41,0x52,0x41,0x53,
                    0x4C,0x8B,0x44,0x24,0x20,
                    0x48,0x89,0xC1,
                    0x48,0xB8, 0,0,0,0,0,0,0,0,
                    0x48,0x83,0xEC,0x28, 0xFF,0xD0, 0x48,0x83,0xC4,0x28,
                    0x41,0x5B,0x41,0x5A,0x41,0x59,0x41,0x58,
                    0x48,0x83,0xC4,0x08,
                    0xE9, 0,0,0,0
                };
                std::memcpy(write_head + write_offset, C_SET, sizeof(C_SET));
                std::memcpy(write_head + write_offset + 18, &fn_addr, 8);
                size_t jmp_off = write_offset + sizeof(C_SET) - 4;
                int32_t ret_rel = static_cast<int32_t>(s.resume_off) - static_cast<int32_t>(jmp_off + 4);
                std::memcpy(write_head + jmp_off, &ret_rel, 4);
                write_offset += sizeof(C_SET);
#else
                static const uint8_t C_SET[] = {
                    0x56,0x57,0x41,0x50,0x41,0x51,0x41,0x52,0x41,0x53,
                    0x48,0x89,0xC7, 0x48,0x89,0xD6, 0x48,0x8B,0x54,0x24,0x30,
                    0x48,0xB8, 0,0,0,0,0,0,0,0,
                    0x48,0x83,0xEC,0x08, 0xFF,0xD0, 0x48,0x83,0xC4,0x08,
                    0x41,0x5B,0x41,0x5A,0x41,0x59,0x41,0x58,0x5F,0x5E,
                    0x48,0x83,0xC4,0x08,
                    0xE9, 0,0,0,0
                };
                std::memcpy(write_head + write_offset, C_SET, sizeof(C_SET));
                std::memcpy(write_head + write_offset + 23, &fn_addr, 8);
                size_t jmp_off = write_offset + sizeof(C_SET) - 4;
                int32_t ret_rel = static_cast<int32_t>(s.resume_off) - static_cast<int32_t>(jmp_off + 4);
                std::memcpy(write_head + jmp_off, &ret_rel, 4);
                write_offset += sizeof(C_SET);
#endif
            }
        }

        // Out-of-line cold divide-by-zero stubs
        for (const auto& d : div0_stubs) {
            size_t stub_start = write_offset;
            int32_t jz_rel = static_cast<int32_t>(stub_start) - static_cast<int32_t>(d.jz_patch_off + 4);
            std::memcpy(write_head + d.jz_patch_off, &jz_rel, sizeof(jz_rel));
            uint64_t fn_addr = reinterpret_cast<uint64_t>(&gsl_bridge_div0);
#if defined(_WIN32)
            static const uint8_t C_DIV0[] = {
                0x41,0x50,0x41,0x51,0x41,0x52,0x41,0x53,
                0x48,0xB8, 0,0,0,0,0,0,0,0,
                0x48,0x83,0xEC,0x20, 0xFF,0xD0, 0x48,0x83,0xC4,0x20,
                0x41,0x5B,0x41,0x5A,0x41,0x59,0x41,0x58,
                0x31,0xC0, 0x31,0xD2,
                0xE9, 0,0,0,0
            };
            std::memcpy(write_head + write_offset, C_DIV0, sizeof(C_DIV0));
            std::memcpy(write_head + write_offset + 10, &fn_addr, 8);
            size_t jmp_off = write_offset + sizeof(C_DIV0) - 4;
            int32_t ret_rel = static_cast<int32_t>(d.resume_off) - static_cast<int32_t>(jmp_off + 4);
            std::memcpy(write_head + jmp_off, &ret_rel, 4);
            write_offset += sizeof(C_DIV0);
#else
            static const uint8_t C_DIV0[] = {
                0x56,0x57,0x41,0x50,0x41,0x51,0x41,0x52,0x41,0x53,
                0x48,0xB8, 0,0,0,0,0,0,0,0,
                0xFF,0xD0,
                0x41,0x5B,0x41,0x5A,0x41,0x59,0x41,0x58,0x5F,0x5E,
                0x31,0xC0, 0x31,0xD2,
                0xE9, 0,0,0,0
            };
            std::memcpy(write_head + write_offset, C_DIV0, sizeof(C_DIV0));
            std::memcpy(write_head + write_offset + 12, &fn_addr, 8);
            size_t jmp_off = write_offset + sizeof(C_DIV0) - 4;
            int32_t ret_rel = static_cast<int32_t>(d.resume_off) - static_cast<int32_t>(jmp_off + 4);
            std::memcpy(write_head + jmp_off, &ret_rel, 4);
            write_offset += sizeof(C_DIV0);
#endif
        }

        for (const auto& jmp : pending_jumps) {
            size_t target_off = line_offsets[jmp.target_line];
            int32_t rel = static_cast<int32_t>(target_off) - static_cast<int32_t>(jmp.patch_offset + 4);
            std::memcpy(write_head + jmp.patch_offset, &rel, sizeof(rel));
        }

        return reinterpret_cast<JITFunc>(arena.rx_ptr + arena_off);
    }

    void compile_and_run(const std::vector<FunctionUnit>& funcs, int64_t* stack_base) {
        while (fn_table.size() < funcs.size()) fn_table.emplace_back(nullptr);
        next_job.store(0, std::memory_order_relaxed);

        for (int core = 0; core < 2; ++core) {
            jit_threads[core] = std::thread([this, &funcs, core]() {
#if defined(__GLIBC__) && !defined(__ANDROID__)
                cpu_set_t cpuset;
                CPU_ZERO(&cpuset);
                CPU_SET(core, &cpuset);
                pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuset);
#elif defined(_WIN32)
                SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)(1ULL << core));
#endif
                while (true) {
                    size_t idx = next_job.fetch_add(1, std::memory_order_relaxed);
                    if (idx >= funcs.size()) break;
                    fn_table[idx].store(patch_function(funcs[idx]), std::memory_order_release);
                }
            });
        }

        JITFunc entry = fn_table[0].load(std::memory_order_acquire);
        while (!entry) {
            cpu_pause();
            entry = fn_table[0].load(std::memory_order_acquire);
        }

        g_compute_start_ns = now_ns();
        entry(stack_base);
        uint64_t t_end = now_ns();

        for (auto& th : jit_threads) if (th.joinable()) th.join();

        double compute_ms = static_cast<double>(t_end - g_compute_start_ns) / 1'000'000.0;
        writer().write_str("\n[Geemeth Compute Time: ");
        writer().write_i64(static_cast<int64_t>(compute_ms));
        writer().put_char('.');
        int64_t frac = static_cast<int64_t>((compute_ms - static_cast<int64_t>(compute_ms)) * 1000.0);
        if (frac < 100) writer().put_char('0');
        if (frac < 10)  writer().put_char('0');
        writer().write_i64(frac);
        writer().write_str(" ms]\n");
        writer().flush();
    }
};

} // namespace Geemeth