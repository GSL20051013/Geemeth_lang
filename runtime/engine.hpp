#pragma once
#include "../core/mem.hpp"
#include "../stencils/ops.hpp"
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
    static size_t emit_xmm_save(uint8_t* dst, uint16_t mask, bool is_save) noexcept {
        size_t n = 0; uint32_t nx = static_cast<uint32_t>(std::popcount(mask));
        if (!nx) return 0;
        uint32_t bytes = nx * 16;
        if (is_save) { dst[n++]=0x48; dst[n++]=0x81; dst[n++]=0xEC; std::memcpy(dst+n, &bytes, 4); n += 4; }
        uint32_t off = ABI_WIN64 ? 0x20 : 0;
        for (uint8_t r = 6; r <= 15; ++r) if (mask & (1u << r)) {
            dst[n++]=0xF3; dst[n++]=0x44; dst[n++]=0x0F; dst[n++]=is_save?0x7F:0x6F;
            uint8_t mr = static_cast<uint8_t>(0x44 | ((r & 7) << 3));
            if (off < 0x80) { dst[n++]=mr; dst[n++]=0x24; dst[n++]=static_cast<uint8_t>(off); }
            else { dst[n++]=static_cast<uint8_t>(mr|0x40); dst[n++]=0x24; std::memcpy(dst+n,&off,4); n+=4; }
            off += 16;
        }
        if (!is_save) { dst[n++]=0x48; dst[n++]=0x81; dst[n++]=0xC4; std::memcpy(dst+n, &bytes, 4); n += 4; }
        return n;
    }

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
        struct StubReloc { uint8_t kind; size_t patch_off, resume_off; };
        thread_local std::vector<size_t>    line_offsets;
        thread_local std::vector<JumpReloc> pending_jumps;
        thread_local std::vector<StubReloc> stubs;
        line_offsets.assign(program.size() + 1, 0);
        pending_jumps.clear(); stubs.clear();

        uint8_t k = 0; uint16_t xmm_mask = 0;
        bool has_calls = false, has_c_calls = false;
        size_t body_size = 0, num_stubs = 0;

        for (const auto& line : program) {
            uint8_t op_cur = 0;
            for (int i = 0; i < line.op_count; ++i) {
                const StencilEntry& st = STENCIL_TABLE[line.opcodes[i]];
                body_size += st.length;
                if (st.flags & SF_CALLS) {
                    has_calls = true;
                    uint8_t op = line.opcodes[i];
                    if (op != OP_CALL && op != OP_CALL_R1 && op != OP_CALL_SELF_R1 && op != OP_CALL_SELF_R1_0) has_c_calls = true;
                }
                if (st.flags & (SF_OOB_GET | SF_OOB_SET | SF_DIV0_CHK)) ++num_stubs;
                for (int r = 0; r < st.reloc_count; ++r) {
                    const auto& rel = st.relocs[r];
                    uint64_t reg = line.operands[op_cur + rel.operand_idx];
                    if (rel.kind >= PATCH_REX_R && rel.kind <= PATCH_OP_ADD_REG) {
                        if (st.flags & SF_XMM) {
                            bool is_gp = (line.opcodes[i]==OP_XI2F_R && rel.operand_idx==1) ||
                                         (line.opcodes[i]==OP_XF2I_R && rel.operand_idx==0) ||
                                         (line.opcodes[i]==OP_X2GP   && rel.operand_idx==0) ||
                                         (line.opcodes[i]==OP_GP2X   && rel.operand_idx==1) ||
                                         ((line.opcodes[i]==OP_XSET_EQ||line.opcodes[i]==OP_XSET_NE||line.opcodes[i]==OP_XSET_LT||
                                           line.opcodes[i]==OP_XSET_LE||line.opcodes[i]==OP_XSET_GT||line.opcodes[i]==OP_XSET_GE) && rel.operand_idx==0) ||
                                         (line.opcodes[i]==OP_XARR_GET && rel.operand_idx>=1) ||
                                         (line.opcodes[i]==OP_XARR_SET && rel.operand_idx<=1) ||
                                         (line.opcodes[i]==OP_XRET_VAL) ? false : false;
                            if (line.opcodes[i]==OP_XI2F_R && rel.operand_idx==1) is_gp=true;
                            else if ((line.opcodes[i]==OP_XF2I_R||line.opcodes[i]==OP_X2GP) && rel.operand_idx==0) is_gp=true;
                            else if (line.opcodes[i]==OP_GP2X && rel.operand_idx==1) is_gp=true;
                            else if (line.opcodes[i]>=OP_XSET_EQ && line.opcodes[i]<=OP_XSET_GE && rel.operand_idx==0) is_gp=true;
                            else if (line.opcodes[i]==OP_XARR_GET && rel.operand_idx>=1) is_gp=true;
                            else if (line.opcodes[i]==OP_XARR_SET && rel.operand_idx<=1) is_gp=true;
                            if (!is_gp && reg >= 6 && reg <= 15) { xmm_mask |= static_cast<uint16_t>(1u << reg); continue; }
                            if (!is_gp) continue;
                        }
                        if      (reg == 12 && k < 1) k = 1; else if (reg == 13 && k < 2) k = 2;
                        else if (reg == 14 && k < 3) k = 3; else if (reg == 15 && k < 4) k = 4;
                        else if (reg == 5  && k < 5) k = 5; else if (reg == 6  && k < 6) k = 6;
                        else if (reg == 7  && k < 7) k = 7;
                    }
                }
                op_cur += st.reloc_count;
            }
        }

        bool need_stack = has_c_calls || xmm_mask != 0 || (has_calls && (k & 1));
        const auto& pro = PROLOGUE_TABLE[need_stack ? 1 : 0][k];
        const auto& epi = EPILOGUE_TABLE[need_stack ? 1 : 0][k];
        size_t xsave_est = static_cast<size_t>(std::popcount(xmm_mask)) * 10 + 16;
        size_t arena_off = arena.allocate(pro.length + xsave_est + body_size + xsave_est + epi.length + 8 + num_stubs * 64);
        uint8_t* wh = arena.rw_ptr + arena_off;
        size_t wo = 0;

        std::memcpy(wh, pro.bytes, pro.length); wo += pro.length;
        wo += emit_xmm_save(wh + wo, xmm_mask, true);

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
                    case PATCH_SELF_REL32:     { int32_t r32 = -static_cast<int32_t>(wo + rel.code_offset + 4); std::memcpy(ps, &r32, 4); break; }
                    default: break;
                    }
                }
                if (st.flags & (SF_RET_VAL | SF_RET_VOID | SF_XRET_VAL)) pending_jumps.push_back({ wo + st.stub_patch_off, program.size() });
                else if (st.flags & SF_OOB_GET)  stubs.push_back({ 0, wo + st.stub_patch_off, wo + st.stub_resume_off });
                else if (st.flags & SF_OOB_SET)  stubs.push_back({ 1, wo + st.stub_patch_off, wo + st.stub_resume_off });
                else if (st.flags & SF_DIV0_CHK) stubs.push_back({ 2, wo + st.stub_patch_off, wo + st.stub_resume_off });
                op_cur += st.reloc_count; wo += st.length;
            }
        }

        wh[wo++] = 0x31; wh[wo++] = 0xC0;
        line_offsets[program.size()] = wo;
        wo += emit_xmm_save(wh + wo, xmm_mask, false);
        std::memcpy(wh + wo, epi.bytes, epi.length); wo += epi.length;

        const uint64_t stub_fns[3] = {
            reinterpret_cast<uint64_t>(&gsl_bridge_arr_oob_get),
            reinterpret_cast<uint64_t>(&gsl_bridge_arr_oob_set),
            reinterpret_cast<uint64_t>(&gsl_bridge_div0)
        };
        for (const auto& s : stubs) {
            const auto& cs = COLD_STUBS[s.kind];
            int32_t jrel = static_cast<int32_t>(wo) - static_cast<int32_t>(s.patch_off + 4);
            std::memcpy(wh + s.patch_off, &jrel, 4);
            std::memcpy(wh + wo, cs.bytes, cs.length);
            std::memcpy(wh + wo + cs.fn_off, &stub_fns[s.kind], 8);
            size_t joff = wo + cs.length - 4;
            int32_t rrel = static_cast<int32_t>(s.resume_off) - static_cast<int32_t>(joff + 4);
            std::memcpy(wh + joff, &rrel, 4);
            wo += cs.length;
        }
        for (const auto& j : pending_jumps) {
            int32_t rel = static_cast<int32_t>(line_offsets[j.target_line]) - static_cast<int32_t>(j.patch_off + 4);
            std::memcpy(wh + j.patch_off, &rel, 4);
        }
        return reinterpret_cast<JITFunc>(arena.rx_ptr + arena_off);
    }

    void compile_and_run(const std::vector<FunctionUnit>& funcs, int64_t* stack_base) {
        if (funcs.empty()) return;
        for (size_t i = fn_table.size(); i < funcs.size(); ++i) fn_table.ensure_slot(i);

        if (funcs.size() == 1) {
            fn_table[0].store(patch_function(funcs[0]), std::memory_order_release);
        } else {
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