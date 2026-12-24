#pragma once
#include "stencils_table.hpp"
#include "runtime_io.hpp"
#include "runtime_ir.hpp"
#include "runtime_arena.hpp"
#include <atomic>
#include <cstring>
#include <thread>
#include <vector>

#if defined(__unix__) || defined(__APPLE__)
#include <pthread.h>
#endif

namespace Geemeth {

class ExecutionEngine {
public:
    DualMappedArena arena;
    std::vector<std::atomic<JITFunc>> fn_table;
    std::atomic<size_t> next_job{0};
    std::thread         jit_threads[2];

    explicit ExecutionEngine(size_t num_funcs) : fn_table(num_funcs) {
        for (auto& f : fn_table) f.store(nullptr, std::memory_order_relaxed);
    }

    ~ExecutionEngine() {
        for (auto& th : jit_threads) if (th.joinable()) th.join();
    }

    JITFunc patch_function(const FunctionUnit& fn) noexcept {
        const auto& program = fn.lines;
        std::vector<size_t> line_offsets(program.size() + 1, 0);

        size_t total_size = sizeof(S_PROLOGUE) + sizeof(S_EPILOGUE) + 8;
        for (const auto& line : program) {
            for (int i = 0; i < line.op_count; ++i) {
                total_size += STENCIL_TABLE[line.opcodes[i]].length;
            }
        }

        size_t arena_off = arena.allocate(total_size);
        uint8_t* write_head = arena.rw_ptr + arena_off;
        size_t write_offset = 0;

        std::memcpy(write_head + write_offset, S_PROLOGUE, sizeof(S_PROLOGUE));
        write_offset += sizeof(S_PROLOGUE);

        struct JumpReloc { size_t patch_offset; uint32_t target_line; };
        std::vector<JumpReloc> pending_jumps;

        for (size_t l_idx = 0; l_idx < program.size(); ++l_idx) {
            line_offsets[l_idx] = write_offset;
            const auto& line = program[l_idx];

            uint8_t operand_cursor = 0;
            for (int i = 0; i < line.op_count; ++i) {
                const StencilEntry& st = STENCIL_TABLE[line.opcodes[i]];
                std::memcpy(write_head + write_offset, st.bytes, st.length);

                for (int r = 0; r < st.reloc_count; ++r) {
                    const auto& reloc = st.relocs[r];
                    uint8_t* patch_site = write_head + write_offset + reloc.code_offset;
                    uint64_t val = line.operands[operand_cursor + reloc.operand_idx];

                    switch (reloc.kind) {
                    case PATCH_REX_R:          patch_site[0] |= static_cast<uint8_t>(((val >> 3) & 1) << 2); break;
                    case PATCH_REX_B:          patch_site[0] |= static_cast<uint8_t>((val >> 3) & 1); break;
                    case PATCH_MODRM_REG:      patch_site[0] |= static_cast<uint8_t>((val & 7) << 3); break;
                    case PATCH_MODRM_RM:       patch_site[0] |= static_cast<uint8_t>(val & 7); break;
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
                        pending_jumps.push_back({ write_offset + reloc.code_offset, static_cast<uint32_t>(val) });
                        break;
                    default: break;
                    }
                }
                operand_cursor += st.reloc_count;
                write_offset += st.length;
            }
        }
        line_offsets[program.size()] = write_offset;

        write_head[write_offset++] = 0x31;
        write_head[write_offset++] = 0xC0;
        std::memcpy(write_head + write_offset, S_EPILOGUE, sizeof(S_EPILOGUE));

        for (const auto& jmp : pending_jumps) {
            size_t target_off = line_offsets[jmp.target_line];
            int32_t rel = static_cast<int32_t>(target_off) - static_cast<int32_t>(jmp.patch_offset + 4);
            std::memcpy(write_head + jmp.patch_offset, &rel, sizeof(rel));
        }

        return reinterpret_cast<JITFunc>(arena.rx_ptr + arena_off);
    }

    void compile_and_run(const std::vector<FunctionUnit>& funcs, int64_t* stack_base) {
        next_job.store(0, std::memory_order_relaxed);
        std::atomic<size_t> done_jobs{0};

        for (int core = 0; core < 2; ++core) {
            jit_threads[core] = std::thread([this, &funcs, &done_jobs, core]() {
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
                    done_jobs.fetch_add(1, std::memory_order_release);
                }
            });
        }

        while (done_jobs.load(std::memory_order_acquire) < funcs.size()) {
            cpu_pause();
        }
        JITFunc entry = fn_table[0].load(std::memory_order_acquire);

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
