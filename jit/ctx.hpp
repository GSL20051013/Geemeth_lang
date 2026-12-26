#pragma once
#include "../runtime/engine.hpp"
#include "../frontend/lexer.hpp"
#include <algorithm>
#include <array>
#include <type_traits>
#include <utility>

namespace Geemeth {

struct Val {
    uint8_t slot{0}; bool is_const{false}; int64_t imm{0}; int cls_idx{-1};
    ValType type{TY_INT}; bool u31{false}; bool is_xmm{false};
};

struct ClassField  { std::string name; FieldKind kind{FLD_WORD}; uint8_t slot_off{0}, bit_pos{0}, bit_cnt{64}, arr_len{0}; int64_t bias{0}; ValType val_type{TY_INT}; };
struct ClassMethod { std::string name; size_t func_id{0}; int ret_cls{-1}; ValType ret_type{TY_INT}; };
struct ClassInfo {
    std::string name; int parent_cls{-1}; bool is_struct{false};
    uint8_t total_slots{1}, next_pack_bit{0}; int16_t cur_pack_slot{-1}; uint16_t total_struct_bits{0};
    std::vector<ClassField> fields; std::vector<ClassMethod> methods;
    StrFlatMap<Val> class_attrs;
    int find_field(std::string_view n)  const noexcept { for (int i = 0; i < (int)fields.size(); ++i)  if (fields[i].name == n) return i; return -1; }
    int find_method(std::string_view n) const noexcept { for (int i = 0; i < (int)methods.size(); ++i) if (methods[i].name == n) return i; return -1; }
};

struct ParamInfo         { std::string name; ValType type{TY_INT}; int cls_idx{-1}; bool has_default{false}; Val default_val{}; };
struct UnrolledDictEntry { uint8_t slot{0}; ValType type{TY_INT}; bool is_xmm{false}; bool present{false}; };
struct UnrolledDict      { StrFlatMap<UnrolledDictEntry> entries; int64_t const_len{0}; bool len_known{true}; };

struct ModuleInfo {
    std::string name; bool is_native{false}; int64_t* mod_ctx{nullptr};
    StrFlatMap<size_t> funcs; StrFlatMap<int> classes;
    StrFlatMap<uint8_t> var_slots; StrFlatMap<ValType> var_types; StrFlatMap<int> var_cls;
};

struct FuncContext {
    size_t fn_id{0}; int self_cls{-1};
    StrFlatMap<uint8_t> var_slots, xmm_var_slots;
    StrFlatSet var_defined;
    StrFlatMap<int> var_cls, list_elem_cls;
    StrFlatMap<ValType> var_types, dict_val_types, dict_key_types, list_elem_types;
    StrFlatMap<UnrolledDict> unrolled_dicts;
    StrFlatMap<std::string> bounded_arr_var;
    std::array<bool, 192> slot_u31{};
    uint8_t next_var_slot{0}, min_spill_slot{7}, next_xmm_reg{6}, next_xmm_temp{3}, next_obj_slot{64}, next_temp_slot{128};
    bool in_pfor_worker{false};
    int16_t tail_acc_slot{-1};
    uint32_t tail_loop_line{0};
    std::string tail_fn_name;
    std::vector<std::string> tail_param_names;
    std::vector<uint8_t> free_var_slots;
    std::vector<uint32_t> break_stack, continue_stack;
    int32_t try_depth{0};
    std::vector<std::vector<uint32_t>> try_fail_jmps;
    StrFlatSet global_vars;
    ValType inferred_ret_type{TY_NONE};
    int     inferred_ret_cls{-1};
    bool    has_return{false};
};

struct CompilerState {
    static constexpr uint8_t HW_VAR_REGS[7]  = { 12, 13, 14, 15, 5, 6, 7 };
    static constexpr uint8_t HW_TEMP_REGS[4] = { 8, 9, 10, 11 };

    std::vector<Token> toks; size_t cur{0}; std::string script_dir{"."};
    std::vector<ClassInfo> classes;
    StrFlatMap<int> class_aliases, func_ret_cls;
    StrFlatMap<size_t> func_ids, loaded_modules, module_aliases;
    StrFlatMap<ValType> func_ret_type;
    std::vector<std::vector<ParamInfo>> func_params;
    StrFlatMap<int64_t> const_list_lens, attr_ids;
    StrFlatMap<const char*> str_pool;
    int64_t next_attr_id{1};

    std::vector<ModuleInfo> modules;
    StrFlatMap<std::pair<size_t, std::string>> imported_symbols;
    std::vector<int64_t*> module_frames;
    std::vector<FuncContext> ctx_stack;
    std::vector<char*> string_arena;
    BumpSlabArena lex_arena;
    ExecutionEngine* engine_ptr{nullptr};
    std::string last_len_ident, last_expr_ident;
    bool next_call_no_live_temps{false};
    std::vector<FunctionUnit> funcs;

    Val      (*cb_expr)(CompilerState&, int, bool){nullptr};
    uint32_t (*cb_cond_jump)(CompilerState&, bool, uint32_t){nullptr};
    void     (*cb_block)(CompilerState&){nullptr};
    void     (*cb_def)(CompilerState&, int){nullptr};
    Val      (*cb_call_fid)(CompilerState&, size_t, const std::vector<Val>&, const std::vector<std::pair<std::string, Val>>&, int, bool, int, ValType){nullptr};
    Val      (*cb_promote_str)(CompilerState&, Val){nullptr};
    Val      (*cb_method)(CompilerState&, Val, std::string_view, std::string_view, int){nullptr};
    int64_t  (*cb_dict_to_str)(int64_t){nullptr};
    int64_t  (*cb_list_to_str)(int64_t){nullptr};
    int64_t  (*cb_set_to_str)(int64_t){nullptr};
    std::vector<std::string> pkg_dir_stack;

    ~CompilerState() { for (char* p : string_arena) delete[] p; for (int64_t* mf : module_frames) delete[] mf; }
    GSL_INLINE const Token& peek(size_t off = 0) const noexcept { return (cur + off < toks.size()) ? toks[cur + off] : toks.back(); }
    GSL_INLINE Token advance() noexcept { return (cur < toks.size()) ? toks[cur++] : toks.back(); }
    GSL_INLINE bool match(Tok t) noexcept { if (peek().type == t) { advance(); return true; } return false; }
    GSL_INLINE void skip_newlines() noexcept { while (match(Tok::Newline)); }
    GSL_INLINE FuncContext& ctx() noexcept { return ctx_stack.back(); }
    GSL_INLINE const FuncContext& ctx() const noexcept { return ctx_stack.back(); }
    GSL_INLINE std::vector<BytecodeLine>& lines() noexcept { return funcs[ctx().fn_id].lines; }
};

struct IrEmitter {
    CompilerState& S;

    static constexpr bool is_hw_slot(uint8_t s) noexcept { return (s < 7) || (s >= 128 && s < 132); }
    static constexpr uint8_t slot_to_hw(uint8_t s) noexcept { return (s < 7) ? CompilerState::HW_VAR_REGS[s] : CompilerState::HW_TEMP_REGS[s - 128]; }
    static constexpr int64_t pack_str8(std::string_view sv) noexcept {
        uint64_t d = 0; for (size_t i = 0; i < sv.size() && i < 8; ++i) d |= static_cast<uint64_t>(static_cast<uint8_t>(sv[i])) << (i * 8);
        return static_cast<int64_t>(d);
    }
    static uint64_t canonical_f64_bits(Val k) noexcept {
        uint64_t r = static_cast<uint64_t>(k.imm);
        return (k.type == TY_FLOAT && ((r << 1) == 0)) ? 0 : r;
    }

    int find_class(std::string_view n) const noexcept {
        if (const int* p = S.class_aliases.find_ptr(n)) return *p;
        for (int i = 0; i < static_cast<int>(S.classes.size()); ++i) if (S.classes[i].name == n) return i;
        return -1;
    }
    const char* intern_str(std::string_view s) {
        if (const char** p = S.str_pool.find_ptr(s)) return *p;
        char* p = new char[s.size() + 1]; if (!s.empty()) std::memcpy(p, s.data(), s.size()); p[s.size()] = '\0';
        S.string_arena.push_back(p); S.str_pool[s] = p; return p;
    }
    void warn(std::string msg) { S.funcs[S.ctx().fn_id].warnings.push_back(std::move(msg)); }

    static uint8_t alloc_slot_from(FuncContext& f) {
        if (!f.free_var_slots.empty()) { uint8_t s = f.free_var_slots.back(); f.free_var_slots.pop_back(); return s; }
        if (f.next_var_slot == 7 && f.min_spill_slot > 7) f.next_var_slot = f.min_spill_slot;
        return f.next_var_slot++;
    }
    uint8_t alloc_hidden() { return alloc_slot_from(S.ctx()); }
    void free_hidden(uint8_t s) { S.ctx().slot_u31[s] = false; S.ctx().free_var_slots.push_back(s); }
    uint8_t alloc_temp()  { if (S.ctx().next_temp_slot >= 190) S.ctx().next_temp_slot = 128; return S.ctx().next_temp_slot++; }
    uint8_t alloc_xtemp() { return (S.ctx().next_xmm_temp <= 5) ? S.ctx().next_xmm_temp++ : 3; }
    void reset_temps() noexcept { S.ctx().next_temp_slot = 128; S.ctx().next_xmm_temp = 3; }

    uint8_t get_var(std::string_view name) {
        if (uint8_t* p = S.ctx().var_slots.find_ptr(name)) return *p;
        uint8_t s = alloc_slot_from(S.ctx()); S.ctx().var_slots[name] = s; return s;
    }
    std::pair<uint8_t, bool> get_xmm_var(std::string_view name) {
        auto& xm = S.ctx().xmm_var_slots;
        if (uint8_t* p = xm.find_ptr(name)) return { *p, (*p >= 6 && *p <= 15) };
        if (S.ctx().next_xmm_reg <= 15) { uint8_t xr = S.ctx().next_xmm_reg++; xm[name] = xr; return { xr, true }; }
        uint8_t ms = alloc_slot_from(S.ctx());
        if (ms < 16) { uint8_t ts = std::max<uint8_t>(16, S.ctx().min_spill_slot); if (S.ctx().next_var_slot < ts) S.ctx().next_var_slot = ts; ms = S.ctx().next_var_slot++; }
        xm[name] = ms; return { ms, false };
    }

    uint32_t emit(uint8_t op, uint64_t a0=0, uint64_t a1=0, uint64_t a2=0, uint64_t a3=0, uint64_t a4=0) {
        uint32_t id = static_cast<uint32_t>(S.lines().size());
        BytecodeLine l{}; l.line_id = id; l.op_count = 1; l.opcodes[0] = op;
        l.operands[0]=a0; l.operands[1]=a1; l.operands[2]=a2; l.operands[3]=a3; l.operands[4]=a4;
        S.lines().push_back(l); return id;
    }
    void emit_imm(uint8_t hw, int64_t imm) {
        emit((imm >= 0 && imm <= static_cast<int64_t>(UINT32_MAX)) ? OP_LOAD_IMM32_R : OP_LOAD_IMM_R, hw, static_cast<uint64_t>(imm));
    }
    uint8_t dst_hw(uint8_t slot, uint8_t fb = 0) noexcept { return is_hw_slot(slot) ? slot_to_hw(slot) : fb; }
    void commit_dst(uint8_t slot, uint8_t hw) { if (!is_hw_slot(slot)) emit(OP_STORE_MEM, slot, hw); }

    uint8_t as_hw(Val v, uint8_t fb) {
        if (v.is_const) { emit_imm(fb, v.imm); return fb; }
        if (v.type == TY_FLOAT && v.is_xmm) { emit(OP_X2GP, fb, v.slot); return fb; }
        if (is_hw_slot(v.slot)) return slot_to_hw(v.slot);
        emit(OP_LOAD_MEM, fb, v.slot); return fb;
    }
    uint8_t as_xmm(Val v, uint8_t sc) {
        if (v.is_const) { int64_t imm = (v.type == TY_FLOAT) ? v.imm : std::bit_cast<int64_t>(static_cast<double>(v.imm)); emit(OP_XLOAD_IMM, sc, static_cast<uint64_t>(imm)); return sc; }
        if (v.type != TY_FLOAT) { uint8_t gh = as_hw(v, 0); emit(OP_XI2F_R, sc, gh); return sc; }
        if (v.is_xmm) return v.slot;
        emit(OP_XLOAD_MEM, sc, v.slot); return sc;
    }

    void store_val(uint8_t dst, Val v) {
        if (v.is_const) {
            if (is_hw_slot(dst)) emit_imm(slot_to_hw(dst), v.imm);
            else { emit_imm(0, v.imm); emit(OP_STORE_MEM, dst, 0); }
            return;
        }
        if (v.type == TY_FLOAT && v.is_xmm) {
            uint8_t gh = as_hw(v, 0);
            if (is_hw_slot(dst)) emit(OP_MOV_RR, slot_to_hw(dst), gh); else emit(OP_STORE_MEM, dst, gh);
            return;
        }
        if (v.slot == dst) return;
        if (is_hw_slot(dst) && is_hw_slot(v.slot)) emit(OP_MOV_RR, slot_to_hw(dst), slot_to_hw(v.slot));
        else { uint8_t s = as_hw(v, 0); if (is_hw_slot(dst)) emit(OP_MOV_RR, slot_to_hw(dst), s); else emit(OP_STORE_MEM, dst, s); }
    }
    void store_xmm(uint8_t dst, bool is_xr, Val v) {
        if (is_xr) {
            if (v.is_const) { int64_t imm = (v.type == TY_FLOAT) ? v.imm : std::bit_cast<int64_t>(static_cast<double>(v.imm)); emit(OP_XLOAD_IMM, dst, static_cast<uint64_t>(imm)); }
            else if (v.type != TY_FLOAT) emit(OP_XI2F_R, dst, as_hw(v, 0));
            else if (v.is_xmm) { if (v.slot != dst) emit(OP_XMOV_RR, dst, v.slot); }
            else emit(OP_XLOAD_MEM, dst, v.slot);
        } else emit(OP_XSTORE_MEM, dst, as_xmm(v, 0));
    }

    void warn_undef(std::string_view name) {
        warn("[Geemeth Warning] NameError: name '" + std::string(name) + "' is not defined (defaulting to 0)");
        uint8_t s = get_var(name); S.ctx().var_defined.insert(name); S.ctx().var_types[name] = TY_INT; S.ctx().slot_u31[s] = true;
        store_val(s, Val{0, true, 0, -1, TY_INT, true});
    }

    Val promote_float(Val v) {
        if (v.type == TY_FLOAT) return v;
        if (v.is_const) return Val{0, true, std::bit_cast<int64_t>(static_cast<double>(v.imm)), -1, TY_FLOAT};
        uint8_t xr = alloc_xtemp(); emit(OP_XI2F_R, xr, as_hw(v, 0));
        return Val{xr, false, 0, -1, TY_FLOAT, false, true};
    }

    template <typename Fn, typename... Args>
    Val call_c(Fn fn, ValType rty, int ts, bool u31, int rcls, Args... args) {
        uint8_t dst = (ts >= 0) ? static_cast<uint8_t>(ts) : alloc_temp();
        uint8_t dh = dst_hw(dst, 0);
        if constexpr (sizeof...(Args) == 0) {
            emit(OP_INPUT_I64, reinterpret_cast<uint64_t>(fn), dh);
        } else if constexpr (sizeof...(Args) == 1) {
            emit(OP_CALL_I64_1, dh, as_hw(args..., 1), reinterpret_cast<uint64_t>(fn));
        } else if constexpr (sizeof...(Args) == 2) {
            Val av[2] = { args... };
            emit(OP_CALL_I64_2, dh, as_hw(av[0], 1), as_hw(av[1], 2), reinterpret_cast<uint64_t>(fn));
        } else if constexpr (sizeof...(Args) == 3) {
            Val vals[3] = { args... }; uint8_t regs[3] = { 255, 255, 255 };
            for (int i = 0; i < 3; ++i)
                if (!vals[i].is_const && !(vals[i].type == TY_FLOAT && vals[i].is_xmm) && is_hw_slot(vals[i].slot))
                    if (uint8_t hw = slot_to_hw(vals[i].slot); hw != 3) regs[i] = hw;
            static constexpr uint8_t SCRATCH[7] = { 0, 1, 2, 8, 9, 10, 11 };
            for (int i = 0; i < 3; ++i) if (regs[i] == 255) {
                uint8_t ch = 0; for (uint8_t c : SCRATCH) if (regs[0] != c && regs[1] != c && regs[2] != c) { ch = c; break; }
                regs[i] = as_hw(vals[i], ch);
            }
            emit(OP_CALL_I64_3, dh, regs[0], regs[1], regs[2], reinterpret_cast<uint64_t>(fn));
        }
        commit_dst(dst, dh);
        return Val{dst, false, 0, rcls, rty, u31};
    }

    template <typename Fn, typename... Args>
    Val call_f(Fn fn, int ts, bool tx, Args... args) {
        uint8_t dx = (tx && ts >= 3 && ts <= 15) ? static_cast<uint8_t>(ts) : alloc_xtemp();
        if constexpr (sizeof...(Args) == 0) {
            uint8_t tmp = alloc_temp(), dh = dst_hw(tmp, 0);
            emit(OP_INPUT_I64, reinterpret_cast<uint64_t>(fn), dh); emit(OP_GP2X, dx, dh);
        } else if constexpr (sizeof...(Args) == 1) {
            Val fx = promote_float(args...);
            if constexpr (std::is_same_v<decltype(fn(0.0)), double>) {
                emit(OP_CALL_F64_1, dx, as_xmm(fx, 0), reinterpret_cast<uint64_t>(fn));
            } else {
                uint8_t tmp = alloc_temp(), dh = dst_hw(tmp, 0);
                emit(OP_CALL_I64_1, dh, as_hw(fx, 1), reinterpret_cast<uint64_t>(fn)); emit(OP_GP2X, dx, dh);
            }
        } else if constexpr (sizeof...(Args) == 2) {
            Val av[2] = { promote_float(args)... };
            if constexpr (std::is_same_v<decltype(fn(0.0, 0.0)), double>) {
                emit(OP_CALL_F64_2, dx, as_xmm(av[0], 0), as_xmm(av[1], 1), reinterpret_cast<uint64_t>(fn));
            } else {
                uint8_t tmp = alloc_temp(), dh = dst_hw(tmp, 0);
                emit(OP_CALL_I64_2, dh, as_hw(av[0], 1), as_hw(av[1], 2), reinterpret_cast<uint64_t>(fn)); emit(OP_GP2X, dx, dh);
            }
        }
        return Val{dx, false, 0, -1, TY_FLOAT, false, true};
    }

    template <typename Fn> Val call_c0(Fn fn, ValType r, int ts=-1, bool u=false)               { return call_c(fn, r, ts, u, -1); }
    template <typename Fn> Val call_c1(Fn fn, Val a0, ValType r, int ts=-1, bool u=false, int rc=-1) { return call_c(fn, r, ts, u, rc, a0); }
    template <typename Fn> Val call_c2(Fn fn, Val a0, Val a1, ValType r, int ts=-1, bool u=false) { return call_c(fn, r, ts, u, -1, a0, a1); }
    template <typename Fn> Val call_c3(Fn fn, Val a0, Val a1, Val a2, ValType r, int ts=-1, bool u=false) { return call_c(fn, r, ts, u, -1, a0, a1, a2); }
    template <typename Fn> Val call_f0(Fn fn, int ts=-1, bool tx=false)                        { return call_f(fn, ts, tx); }
    template <typename Fn> Val call_f1(Fn fn, Val a0, int ts=-1, bool tx=false)                { return call_f(fn, ts, tx, a0); }
    template <typename Fn> Val call_f2(Fn fn, Val a0, Val a1, int ts=-1, bool tx=false)        { return call_f(fn, ts, tx, a0, a1); }
    template <typename Fn> Val call_v0(Fn fn)        { emit(OP_CALL_VOID, reinterpret_cast<uint64_t>(fn)); return Val{0, true, 0, -1, TY_NONE, true}; }
    template <typename Fn> Val call_v1(Fn fn, Val a) { emit(OP_PRINT_I64, as_hw(a, 0), reinterpret_cast<uint64_t>(fn)); return Val{0, true, 0, -1, TY_NONE, true}; }

    void patch_jmp(uint32_t li, uint32_t tgt) {
        uint8_t op = S.lines()[li].opcodes[0];
        if (op == OP_JMP) S.lines()[li].operands[0] = tgt;
        else if (op == OP_TEST_JZ || op == OP_TEST_JNZ || op == OP_FTEST_JZ || op == OP_FTEST_JNZ || op == OP_XTEST_JZ || op == OP_XTEST_JNZ) S.lines()[li].operands[1] = tgt;
        else if (op == OP_MOD_Z_JMP || op == OP_MOD_NZ_JMP) S.lines()[li].operands[4] = tgt;
        else if (op == OP_MOD_Z_JMP_FAST || op == OP_MOD_NZ_JMP_FAST) S.lines()[li].operands[3] = tgt;
        else S.lines()[li].operands[2] = tgt;
    }

    size_t find_block_end(size_t si) const noexcept {
        size_t i = si; while (i < S.toks.size() && S.toks[i].type == Tok::Newline) ++i;
        if (i < S.toks.size() && S.toks[i].type == Tok::Indent) {
            int d = 1; ++i;
            while (i < S.toks.size() && d > 0) { if (S.toks[i].type == Tok::Indent) ++d; else if (S.toks[i].type == Tok::Dedent) --d; ++i; }
            return i;
        }
        while (i < S.toks.size() && S.toks[i].type != Tok::Newline && S.toks[i].type != Tok::Dedent && S.toks[i].type != Tok::Eof) ++i;
        return i;
    }
    void invalidate_u31(size_t si, std::string_view excl = {}) {
        size_t ei = find_block_end(si);
        for (size_t i = si; i + 1 < ei; ++i) if (S.toks[i].type == Tok::Ident && S.toks[i].text != excl) {
            Tok nt = S.toks[i + 1].type;
            if (nt >= Tok::Assign && nt <= Tok::ShrAssign) {
                if (uint8_t* p = S.ctx().var_slots.find_ptr(S.toks[i].text)) S.ctx().slot_u31[*p] = false;
                S.ctx().bounded_arr_var.erase(S.toks[i].text);
            }
        }
    }
    bool is_inbounds(Val idx, std::string_view arr) const noexcept {
        if (idx.is_const) if (const int64_t* lp = S.const_list_lens.find_ptr(arr)) if (idx.imm >= 0 && idx.imm < *lp) return true;
        if (!idx.is_const && !S.last_expr_ident.empty()) if (const std::string* b = S.ctx().bounded_arr_var.find_ptr(S.last_expr_ident)) return *b == arr;
        return false;
    }
    void pre_alloc_hot(FuncContext& fc, size_t si, bool is_main) {
        StrFlatMap<uint64_t> sc(32); StrFlatSet float_hint(16);
        std::vector<bool> loop_st; int ld = 0, bd = 0; bool pl = false;
        for (size_t i = si; i < S.toks.size(); ++i) {
            const Token& tk = S.toks[i]; if (tk.type == Tok::Eof) break;
            if (is_main && (tk.type == Tok::Def || tk.type == Tok::Class) && bd == 0) {
                ++i; while (i < S.toks.size() && S.toks[i].type != Tok::Indent && S.toks[i].type != Tok::Eof) ++i;
                int d = (i < S.toks.size() && S.toks[i].type == Tok::Indent) ? 1 : 0;
                while (++i < S.toks.size() && d > 0) { if (S.toks[i].type == Tok::Indent) ++d; else if (S.toks[i].type == Tok::Dedent) --d; }
                --i; continue;
            }
            if (tk.type == Tok::While || tk.type == Tok::For || tk.type == Tok::PFor) pl = true;
            if (tk.type == Tok::Indent) { ++bd; loop_st.push_back(pl); if (pl) ++ld; pl = false; }
            else if (tk.type == Tok::Dedent) {
                if (!bd && !is_main) break; --bd;
                if (!loop_st.empty()) { if (loop_st.back()) --ld; loop_st.pop_back(); }
                if (!bd && !is_main) break;
            } else if (tk.type == Tok::Ident) {
                if ((i + 1 < S.toks.size() && S.toks[i + 1].type == Tok::LParen) || (i > 0 && S.toks[i - 1].type == Tok::Dot)) continue;
                sc[tk.text] += (1ULL << std::min(ld * 3, 18));
                if (i + 2 < S.toks.size() && S.toks[i + 1].type == Tok::Colon && S.toks[i + 2].type == Tok::FloatCast) float_hint.insert(tk.text);
                if (i + 1 < S.toks.size() && (S.toks[i + 1].type == Tok::Assign || S.toks[i + 1].type == Tok::DivAssign)) {
                    if (S.toks[i + 1].type == Tok::DivAssign) float_hint.insert(tk.text);
                    for (size_t j = i + 2; j < S.toks.size() && S.toks[j].type != Tok::Newline && S.toks[j].type != Tok::Dedent; ++j) {
                        Tok jt = S.toks[j].type;
                        if (jt == Tok::FloatLit || jt == Tok::Slash || jt == Tok::FloatCast ||
                            (jt == Tok::Ident && (S.toks[j].text == "sqrt" || S.toks[j].text == "sin" || S.toks[j].text == "cos" ||
                             S.toks[j].text == "log" || S.toks[j].text == "exp" || float_hint.count(S.toks[j].text)))) {
                            float_hint.insert(tk.text); break;
                        }
                    }
                }
            }
        }
        std::vector<std::pair<uint64_t, std::string_view>> rk; rk.reserve(sc.size());
        sc.for_each([&](std::string_view n, uint64_t v) { if (!fc.var_slots.count(n) && !float_hint.count(n)) rk.push_back({v, n}); });
        std::sort(rk.begin(), rk.end(), [](auto& a, auto& b) { return a.first > b.first; });
        for (auto& [v, n] : rk) { (void)v; fc.var_slots[n] = alloc_slot_from(fc); }
    }
};

} // namespace Geemeth