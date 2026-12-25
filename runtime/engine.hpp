#pragma once
#include "../core/mem.hpp"
#include "../stencils/table.hpp"
#include "arena_pool.hpp"

#if defined(__unix__) || defined(__APPLE__)
#include <pthread.h>
#endif

namespace Geemeth {

class FnSlotTable {
    static constexpr size_t CHUNK_BITS = 8, CHUNK_SIZE = 256, MAX_CHUNKS = 256;
    std::atomic<JITFunc>* chunks[MAX_CHUNKS]{};
    size_t count{0};
public:
    ~FnSlotTable() { for (size_t i = 0; i < MAX_CHUNKS; ++i) delete[] chunks[i]; }
    std::atomic<JITFunc>* ensure_slot(size_t idx) noexcept {
        size_t c = idx >> CHUNK_BITS, o = idx & (CHUNK_SIZE - 1);
        if (GSL_UNLIKELY(!chunks[c])) chunks[c] = new std::atomic<JITFunc>[CHUNK_SIZE]();
        if (idx >= count) count = idx + 1;
        return &chunks[c][o];
    }
    GSL_INLINE std::atomic<JITFunc>& operator[](size_t idx) noexcept {
        return chunks[idx >> CHUNK_BITS][idx & (CHUNK_SIZE - 1)];
    }
    GSL_INLINE size_t size() const noexcept { return count; }
};

class ExecutionEngine {
public:
    DualMappedArena     arena;
    FnSlotTable         fn_table;
    std::atomic<size_t> next_job{0};
    std::thread         jit_threads[2];
    WorkerPool          pool;

    explicit ExecutionEngine(size_t init = 1) {
        for (size_t i = 0; i < init; ++i) fn_table.ensure_slot(i);
        active_worker_pool() = &pool;
    }
    ~ExecutionEngine() {
        for (auto& th : jit_threads) if (th.joinable()) th.join();
        if (active_worker_pool() == &pool) active_worker_pool() = nullptr;
    }
    uint64_t ensure_fn_slot(size_t idx) noexcept { return reinterpret_cast<uint64_t>(fn_table.ensure_slot(idx)); }

    JITFunc patch_function(const FunctionUnit& fn) noexcept {
        for (const auto& w : fn.warnings) emit_warning(w.c_str());

        const auto& program = fn.lines;
        struct JumpReloc { size_t patch_off, target_line; };
        struct OOBStub   { bool is_set; size_t jae_off, resume_off; };
        struct Div0Stub  { size_t jz_off, resume_off; };
        thread_local std::vector<size_t>    line_offsets;
        thread_local std::vector<JumpReloc> pending_jumps;
        thread_local std::vector<OOBStub>   oob_stubs;
        thread_local std::vector<Div0Stub>  div0_stubs;
        line_offsets.assign(program.size() + 1, 0);
        pending_jumps.clear(); oob_stubs.clear(); div0_stubs.clear();

        uint8_t k = 0;
        bool has_calls = false, has_c_calls = false, uses_xmm = false;
        size_t body_size = 0, num_chk = 0, num_div = 0;

        for (const auto& line : program) {
            for (int i = 0; i < line.op_count; ++i) {
                uint8_t op = line.opcodes[i];
                const StencilEntry& st = STENCIL_TABLE[op];
                body_size += st.length;
                if (st.flags & SF_CALLS) {
                    has_calls = true;
                    if (op != OP_CALL && op != OP_CALL_R1 && op != OP_CALL_SELF_R1 && op != OP_CALL_SELF_R1_0) {
                        has_c_calls = true;
                    }
                }
                if (st.flags & (SF_OOB_GET | SF_OOB_SET)) ++num_chk;
                if (st.flags & SF_DIV0_CHK) ++num_div;
                if (st.flags & SF_XMM) { uses_xmm = true; continue; }
                for (int r = 0; r < st.reloc_count; ++r) {
                    const auto& rel = st.relocs[r];
                    if (rel.kind >= PATCH_REX_R && rel.kind <= PATCH_OP_ADD_REG) {
                        uint64_t reg = line.operands[rel.operand_idx];
                        if (reg == 12 && k < 1) k = 1; else if (reg == 13 && k < 2) k = 2;
                        else if (reg == 14 && k < 3) k = 3; else if (reg == 15 && k < 4) k = 4;
                        else if (reg == 5  && k < 5) k = 5; else if (reg == 6  && k < 6) k = 6;
                        else if (reg == 7  && k < 7) k = 7;
                    }
                }
            }
        }

        // Pure-JIT functions with even k (1,3,5,7 pushes incl. rbx) are already 16-byte aligned with 0 sub rsp
        bool need_stack_pro = has_c_calls || (has_calls && (k & 1));
        const uint8_t* pro_b = uses_xmm ? S_PROLOGUE_XMM : PROLOGUE_TABLE[need_stack_pro ? 1 : 0][k].bytes;
        size_t         pro_l = uses_xmm ? sizeof(S_PROLOGUE_XMM) : PROLOGUE_TABLE[need_stack_pro ? 1 : 0][k].length;
        const uint8_t* epi_b = uses_xmm ? S_EPILOGUE_XMM : EPILOGUE_TABLE[need_stack_pro ? 1 : 0][k].bytes;
        size_t         epi_l = uses_xmm ? sizeof(S_EPILOGUE_XMM) : EPILOGUE_TABLE[need_stack_pro ? 1 : 0][k].length;
        size_t arena_off = arena.allocate(pro_l + body_size + epi_l + 8 + num_chk * 64 + num_div * 48);
        uint8_t* wh = arena.rw_ptr + arena_off;
        size_t wo = 0;
        std::memcpy(wh, pro_b, pro_l); wo += pro_l;

        for (size_t l_idx = 0; l_idx < program.size(); ++l_idx) {
            line_offsets[l_idx] = wo;
            const auto& line = program[l_idx];
            uint8_t op_cur = 0;
            for (int i = 0; i < line.op_count; ++i) {
                const StencilEntry& st = STENCIL_TABLE[line.opcodes[i]];
                std::memcpy(wh + wo, st.bytes, st.length);
                for (int r = 0; r < st.reloc_count; ++r) {
                    const auto& rel = st.relocs[r];
                    uint8_t* ps = wh + wo + rel.code_offset;
                    uint64_t val = line.operands[op_cur + rel.operand_idx];
                    switch (rel.kind) {
                    case PATCH_REX_R:          ps[0] |= static_cast<uint8_t>(((val >> 3) & 1) << 2); break;
                    case PATCH_REX_X:          ps[0] |= static_cast<uint8_t>(((val >> 3) & 1) << 1); break;
                    case PATCH_REX_B:          ps[0] |= static_cast<uint8_t>((val >> 3) & 1); break;
                    case PATCH_MODRM_REG:      ps[0] |= static_cast<uint8_t>((val & 7) << 3); break;
                    case PATCH_MODRM_RM:       ps[0] |= static_cast<uint8_t>(val & 7); break;
                    case PATCH_SIB_INDEX:      ps[0] |= static_cast<uint8_t>((val & 7) << 3); break;
                    case PATCH_SIB_BASE:       ps[0] |= static_cast<uint8_t>(val & 7); break;
                    case PATCH_OP_ADD_REG:     ps[0] = static_cast<uint8_t>(ps[0] + (val & 7)); break;
                    case PATCH_IMM8:           ps[0] = static_cast<uint8_t>(val); break;
                    case PATCH_IMM32:          { int32_t v32 = static_cast<int32_t>(val); std::memcpy(ps, &v32, 4); break; }
                    case PATCH_IMM64:          std::memcpy(ps, &val, 8); break;
                    case PATCH_DISP32_CTX:     { int32_t d = static_cast<int32_t>(val * 8); std::memcpy(ps, &d, 4); break; }
                    case PATCH_META_BYTE0:     ps[0] = static_cast<uint8_t>(val & 0xFF); break;
                    case PATCH_META_BYTE1:     ps[0] = static_cast<uint8_t>((val >> 8) & 0xFF); break;
                    case PATCH_META_DISP32_HI: { int32_t d = static_cast<int32_t>((val >> 16) & 0xFFFF) * 8; std::memcpy(ps, &d, 4); break; }
                    case PATCH_REL32_JMP:      pending_jumps.push_back({ wo + rel.code_offset, static_cast<size_t>(val) }); break;
                    case PATCH_SELF_REL32: {
                        int32_t r32 = -static_cast<int32_t>(wo + rel.code_offset + 4);
                        std::memcpy(ps, &r32, 4);
                        break;
                    }
                    default: break;
                    }
                }
                if (st.flags & SF_RET_VAL)       pending_jumps.push_back({ wo + 4, program.size() });
                else if (st.flags & SF_RET_VOID) pending_jumps.push_back({ wo + 3, program.size() });
                else if (st.flags & SF_XRET_VAL) pending_jumps.push_back({ wo + 6, program.size() });
                else if (st.flags & SF_OOB_GET)  oob_stubs.push_back({ false, wo + 11, wo + 23 });
                else if (st.flags & SF_OOB_SET)  oob_stubs.push_back({ true,  wo + 13, wo + 26 });
                else if (st.flags & SF_DIV0_CHK) div0_stubs.push_back({ wo + 5, wo + 36 });
                op_cur += st.reloc_count;
                wo += st.length;
            }
        }

        wh[wo++] = 0x31; wh[wo++] = 0xC0;
        line_offsets[program.size()] = wo;
        std::memcpy(wh + wo, epi_b, epi_l); wo += epi_l;

        auto emit_stub = [&](size_t patch_off, size_t resume_off, const uint8_t* code, size_t sz, size_t fn_off, uint64_t fn_addr) {
            int32_t jrel = static_cast<int32_t>(wo) - static_cast<int32_t>(patch_off + 4);
            std::memcpy(wh + patch_off, &jrel, 4);
            std::memcpy(wh + wo, code, sz);
            std::memcpy(wh + wo + fn_off, &fn_addr, 8);
            size_t joff = wo + sz - 4;
            int32_t rrel = static_cast<int32_t>(resume_off) - static_cast<int32_t>(joff + 4);
            std::memcpy(wh + joff, &rrel, 4);
            wo += sz;
        };

#if defined(_WIN32)
        static const uint8_t C_GET[]  = { 0x41,0x50,0x41,0x51,0x41,0x52,0x41,0x53, 0x48,0x89,0xC1, 0x48,0xB8,0,0,0,0,0,0,0,0, 0x48,0x83,0xEC,0x20,0xFF,0xD0,0x48,0x83,0xC4,0x20, 0x41,0x5B,0x41,0x5A,0x41,0x59,0x41,0x58, 0xE9,0,0,0,0 };
        static const uint8_t C_SET[]  = { 0x41,0x50,0x41,0x51,0x41,0x52,0x41,0x53, 0x4C,0x8B,0x44,0x24,0x20, 0x48,0x89,0xC1, 0x48,0xB8,0,0,0,0,0,0,0,0, 0x48,0x83,0xEC,0x28,0xFF,0xD0,0x48,0x83,0xC4,0x28, 0x41,0x5B,0x41,0x5A,0x41,0x59,0x41,0x58, 0x48,0x83,0xC4,0x08, 0xE9,0,0,0,0 };
        static const uint8_t C_DIV0[] = { 0x41,0x50,0x41,0x51,0x41,0x52,0x41,0x53, 0x48,0xB8,0,0,0,0,0,0,0,0, 0x48,0x83,0xEC,0x20,0xFF,0xD0,0x48,0x83,0xC4,0x20, 0x41,0x5B,0x41,0x5A,0x41,0x59,0x41,0x58, 0x31,0xC0,0x31,0xD2, 0xE9,0,0,0,0 };
        constexpr size_t O_GET = 13, O_SET = 18, O_DIV = 10;
#else
        static const uint8_t C_GET[]  = { 0x56,0x57,0x41,0x50,0x41,0x51,0x41,0x52,0x41,0x53, 0x48,0x89,0xC7,0x48,0x89,0xD6, 0x48,0xB8,0,0,0,0,0,0,0,0, 0xFF,0xD0, 0x41,0x5B,0x41,0x5A,0x41,0x59,0x41,0x58,0x5F,0x5E, 0xE9,0,0,0,0 };
        static const uint8_t C_SET[]  = { 0x56,0x57,0x41,0x50,0x41,0x51,0x41,0x52,0x41,0x53, 0x48,0x89,0xC7,0x48,0x89,0xD6,0x48,0x8B,0x54,0x24,0x30, 0x48,0xB8,0,0,0,0,0,0,0,0, 0x48,0x83,0xEC,0x08,0xFF,0xD0,0x48,0x83,0xC4,0x08, 0x41,0x5B,0x41,0x5A,0x41,0x59,0x41,0x58,0x5F,0x5E, 0x48,0x83,0xC4,0x08, 0xE9,0,0,0,0 };
        static const uint8_t C_DIV0[] = { 0x56,0x57,0x41,0x50,0x41,0x51,0x41,0x52,0x41,0x53, 0x48,0xB8,0,0,0,0,0,0,0,0, 0xFF,0xD0, 0x41,0x5B,0x41,0x5A,0x41,0x59,0x41,0x58,0x5F,0x5E, 0x31,0xC0,0x31,0xD2, 0xE9,0,0,0,0 };
        constexpr size_t O_GET = 18, O_SET = 23, O_DIV = 12;
#endif
        for (const auto& s : oob_stubs) {
            if (!s.is_set) emit_stub(s.jae_off, s.resume_off, C_GET, sizeof(C_GET), O_GET, reinterpret_cast<uint64_t>(&gsl_bridge_arr_oob_get));
            else           emit_stub(s.jae_off, s.resume_off, C_SET, sizeof(C_SET), O_SET, reinterpret_cast<uint64_t>(&gsl_bridge_arr_oob_set));
        }
        for (const auto& d : div0_stubs) emit_stub(d.jz_off, d.resume_off, C_DIV0, sizeof(C_DIV0), O_DIV, reinterpret_cast<uint64_t>(&gsl_bridge_div0));

        for (const auto& j : pending_jumps) {
            int32_t rel = static_cast<int32_t>(line_offsets[j.target_line]) - static_cast<int32_t>(j.patch_off + 4);
            std::memcpy(wh + j.patch_off, &rel, 4);
        }
        return reinterpret_cast<JITFunc>(arena.rx_ptr + arena_off);
    }

    void compile_and_run(const std::vector<FunctionUnit>& funcs, int64_t* stack_base) {
        for (size_t i = fn_table.size(); i < funcs.size(); ++i) fn_table.ensure_slot(i);
        next_job.store(0, std::memory_order_relaxed);
        for (int core = 0; core < 2; ++core) {
            jit_threads[core] = std::thread([this, &funcs, core]() {
#if defined(__GLIBC__) && !defined(__ANDROID__)
                cpu_set_t cs; CPU_ZERO(&cs); CPU_SET(core, &cs); pthread_setaffinity_np(pthread_self(), sizeof(cs), &cs);
#elif defined(_WIN32)
                SetThreadAffinityMask(GetCurrentThread(), static_cast<DWORD_PTR>(1ULL << core));
#endif
                while (true) {
                    size_t idx = next_job.fetch_add(1, std::memory_order_relaxed);
                    if (idx >= funcs.size()) break;
                    fn_table[idx].store(patch_function(funcs[idx]), std::memory_order_release);
                }
            });
        }
        JITFunc entry = fn_table[0].load(std::memory_order_acquire);
        while (!entry) { cpu_pause(); entry = fn_table[0].load(std::memory_order_acquire); }

        g_compute_start_ns = now_ns();
        entry(stack_base);
        uint64_t t_end = now_ns();
        for (auto& th : jit_threads) if (th.joinable()) th.join();

        double ms = static_cast<double>(t_end - g_compute_start_ns) / 1'000'000.0;
        writer().write_str("\n[Geemeth Compute Time: ");
        writer().write_i64(static_cast<int64_t>(ms));
        writer().put_char('.');
        int64_t frac = static_cast<int64_t>((ms - static_cast<int64_t>(ms)) * 1000.0);
        if (frac < 100) writer().put_char('0');
        if (frac < 10)  writer().put_char('0');
        writer().write_i64(frac);
        writer().write_str(" ms]\n");
        writer().flush();
    }
};

} // namespace Geemeth
