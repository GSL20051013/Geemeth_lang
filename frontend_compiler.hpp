#pragma once
#include "runtime_engine.hpp"
#include "frontend_lexer.hpp"
#include "frontend_types.hpp"
#include <algorithm>
#include <bit>
#include <climits>
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string_view>

namespace Geemeth {

extern "C" inline int64_t gsl_bridge_call_fn_ctx(int64_t fn_slot_addr, int64_t ctx_ptr) noexcept {
    auto* slot = reinterpret_cast<std::atomic<JITFunc>*>(fn_slot_addr);
    JITFunc fn = slot->load(std::memory_order_acquire);
    while (!fn) {
        cpu_pause();
        fn = slot->load(std::memory_order_acquire);
    }
    return fn(reinterpret_cast<int64_t*>(ctx_ptr));
}

class Compiler {
    static constexpr uint8_t HW_VAR_REGS[7]  = { 12, 13, 14, 15, 5, 6, 7 };
    static constexpr uint8_t HW_TEMP_REGS[4] = { 8, 9, 10, 11 };

    std::vector<Token> toks;
    size_t cur{0};
    std::string script_dir{"."};

    std::vector<ClassInfo> classes;
    std::unordered_map<std::string, int>                    class_aliases;
    std::unordered_map<std::string, size_t>                 func_ids;
    std::unordered_map<std::string, int>                    func_ret_cls;
    std::unordered_map<std::string, ValType>                func_ret_type;
    std::unordered_map<size_t, std::vector<ParamInfo>>      func_params;
    std::unordered_map<std::string, int64_t>                const_list_lens;
    std::unordered_map<std::string, const char*>            str_pool;
    std::unordered_map<std::string, int64_t>                attr_ids;
    int64_t                                                 next_attr_id{1};

    std::vector<ModuleInfo>                                 modules;
    std::unordered_map<std::string, size_t>                 loaded_modules;   // mod_name -> modules idx
    std::unordered_map<std::string, size_t>                 module_aliases;   // alias -> modules idx
    std::unordered_map<std::string, std::pair<size_t, std::string>> imported_symbols; // local_name -> (mod_idx, orig_name)
    std::vector<int64_t*>                                   module_frames;

    std::vector<FuncContext> ctx_stack;
    std::vector<char*>       string_arena;
    ExecutionEngine*         engine_ptr{nullptr};
    std::string              last_len_ident;
    std::string              last_expr_ident;

    const Token& peek(size_t off = 0) const noexcept {
        return (cur + off < toks.size()) ? toks[cur + off] : toks.back();
    }
    Token advance() noexcept { return (cur < toks.size()) ? toks[cur++] : toks.back(); }
    bool match(Tok t) noexcept { if (peek().type == t) { advance(); return true; } return false; }
    void skip_newlines() { while (match(Tok::Newline)); }

    FuncContext& ctx() noexcept { return ctx_stack.back(); }
    std::vector<BytecodeLine>& lines() noexcept { return funcs[ctx().fn_id].lines; }

    static constexpr bool is_hw_slot(uint8_t s) noexcept {
        return (s < 7) || (s >= 128 && s < 132);
    }
    static constexpr uint8_t slot_to_hw(uint8_t s) noexcept {
        if (s < 7) return HW_VAR_REGS[s];
        return HW_TEMP_REGS[s - 128];
    }

    static constexpr int64_t pack_str8(std::string_view sv) noexcept {
        uint64_t d = 0;
        for (size_t i = 0; i < sv.size() && i < 8; ++i) {
            d |= static_cast<uint64_t>(static_cast<uint8_t>(sv[i])) << (i * 8);
        }
        return static_cast<int64_t>(d);
    }

    static uint64_t canonical_dict_key_bits(Val k) noexcept {
        uint64_t raw = static_cast<uint64_t>(k.imm);
        if (k.type == TY_FLOAT && ((raw << 1) == 0)) return 0;
        return raw;
    }

    int64_t get_attr_id(const std::string& name) {
        auto it = attr_ids.find(name);
        if (it != attr_ids.end()) return it->second;
        int64_t id = next_attr_id++;
        attr_ids[name] = id;
        return id;
    }

    static uint8_t alloc_slot_from(FuncContext& fctx) {
        if (!fctx.free_var_slots.empty()) {
            uint8_t s = fctx.free_var_slots.back();
            fctx.free_var_slots.pop_back();
            return s;
        }
        if (fctx.next_var_slot == 7 && fctx.min_spill_slot > 7) {
            fctx.next_var_slot = fctx.min_spill_slot;
        }
        return fctx.next_var_slot++;
    }

    uint8_t alloc_hidden_slot() { return alloc_slot_from(ctx()); }
    void free_hidden_slot(uint8_t s) {
        ctx().slot_u31[s] = false;
        ctx().free_var_slots.push_back(s);
    }

    int find_class(const std::string& n) const noexcept {
        auto it = class_aliases.find(n);
        if (it != class_aliases.end()) return it->second;
        for (int i = 0; i < static_cast<int>(classes.size()); ++i) if (classes[i].name == n) return i;
        return -1;
    }

    uint8_t get_var(const std::string& name) {
        auto& m = ctx().var_slots;
        auto it = m.find(name);
        if (it != m.end()) return it->second;
        uint8_t s = alloc_slot_from(ctx());
        m[name] = s;
        return s;
    }

    void warn_undefined_var(const std::string& name) {
        funcs[ctx().fn_id].warnings.push_back(
            "[Geemeth Warning] NameError: name '" + name + "' is not defined (defaulting to 0)");
        uint8_t s = get_var(name);
        ctx().var_defined.insert(name);
        ctx().var_types[name] = TY_INT;
        ctx().slot_u31[s] = true;
        store_val_to_slot(s, Val{0, true, 0, -1, TY_INT, true});
    }

    std::pair<uint8_t, bool> get_xmm_var(const std::string& name) {
        auto& xm = ctx().xmm_var_slots;
        auto it = xm.find(name);
        if (it != xm.end()) {
            uint8_t s = it->second;
            return { s, (s >= 6 && s <= 15) };
        }
        if (ctx().next_xmm_reg <= 15) {
            uint8_t xr = ctx().next_xmm_reg++;
            xm[name] = xr;
            return { xr, true };
        }
        uint8_t mem_s = alloc_slot_from(ctx());
        if (mem_s < 16) {
            uint8_t tmp_s = ctx().min_spill_slot < 16 ? 16 : ctx().min_spill_slot;
            if (ctx().next_var_slot < tmp_s) ctx().next_var_slot = tmp_s;
            mem_s = ctx().next_var_slot++;
        }
        xm[name] = mem_s;
        return { mem_s, false };
    }

    uint8_t alloc_temp() {
        if (ctx().next_temp_slot >= 190) ctx().next_temp_slot = 128;
        return ctx().next_temp_slot++;
    }

    uint8_t alloc_xtemp() {
        if (ctx().next_xmm_temp <= 5) return ctx().next_xmm_temp++;
        return 3;
    }

    void reset_temps() noexcept {
        ctx().next_temp_slot = 128;
        ctx().next_xmm_temp  = 3;
    }

    const char* intern_str(const std::string& s) {
        auto it = str_pool.find(s);
        if (it != str_pool.end()) return it->second;
        char* p = new char[s.size() + 1];
        std::memcpy(p, s.c_str(), s.size() + 1);
        string_arena.push_back(p);
        str_pool[s] = p;
        return p;
    }

    uint32_t emit(uint8_t op, uint64_t a0 = 0, uint64_t a1 = 0, uint64_t a2 = 0, uint64_t a3 = 0, uint64_t a4 = 0) {
        uint32_t id = static_cast<uint32_t>(lines().size());
        BytecodeLine l{};
        l.line_id = id;
        l.op_count = 1;
        l.opcodes[0] = op;
        l.operands[0] = a0;
        l.operands[1] = a1;
        l.operands[2] = a2;
        l.operands[3] = a3;
        l.operands[4] = a4;
        lines().push_back(l);
        return id;
    }

    void emit_load_imm_hw(uint8_t hw, int64_t imm) {
        if (imm >= 0 && imm <= static_cast<int64_t>(UINT32_MAX)) {
            emit(OP_LOAD_IMM32_R, hw, static_cast<uint64_t>(imm));
        } else {
            emit(OP_LOAD_IMM_R, hw, static_cast<uint64_t>(imm));
        }
    }

    uint8_t as_hw(Val v, uint8_t fallback_hw) {
        if (v.is_const) {
            emit_load_imm_hw(fallback_hw, v.imm);
            return fallback_hw;
        }
        if (v.type == TY_FLOAT && v.is_xmm) {
            emit(OP_X2GP, fallback_hw, v.slot);
            return fallback_hw;
        }
        if (is_hw_slot(v.slot)) return slot_to_hw(v.slot);
        emit(OP_LOAD_MEM, fallback_hw, v.slot);
        return fallback_hw;
    }

    uint8_t as_xmm(Val v, uint8_t scratch_xmm) {
        if (v.is_const) {
            int64_t imm = (v.type == TY_FLOAT) ? v.imm : std::bit_cast<int64_t>(static_cast<double>(v.imm));
            emit(OP_XLOAD_IMM, scratch_xmm, static_cast<uint64_t>(imm));
            return scratch_xmm;
        }
        if (v.type != TY_FLOAT) {
            uint8_t gh = as_hw(v, 0);
            emit(OP_XI2F_R, scratch_xmm, gh);
            return scratch_xmm;
        }
        if (v.is_xmm) return v.slot;
        emit(OP_XLOAD_MEM, scratch_xmm, v.slot);
        return scratch_xmm;
    }

    uint8_t dst_hw(uint8_t slot, uint8_t fallback_hw = 0) noexcept {
        return is_hw_slot(slot) ? slot_to_hw(slot) : fallback_hw;
    }

    void commit_dst(uint8_t slot, uint8_t hw) {
        if (!is_hw_slot(slot)) emit(OP_STORE_MEM, slot, hw);
    }

    void store_val_to_slot(uint8_t dst_slot, Val v) {
        if (v.is_const) {
            if (is_hw_slot(dst_slot)) {
                emit_load_imm_hw(slot_to_hw(dst_slot), v.imm);
            } else {
                emit_load_imm_hw(0, v.imm);
                emit(OP_STORE_MEM, dst_slot, 0);
            }
            return;
        }
        if (v.type == TY_FLOAT && v.is_xmm) {
            uint8_t gh = as_hw(v, 0);
            if (is_hw_slot(dst_slot)) emit(OP_MOV_RR, slot_to_hw(dst_slot), gh);
            else emit(OP_STORE_MEM, dst_slot, gh);
            return;
        }
        if (v.slot == dst_slot) return;
        if (is_hw_slot(dst_slot) && is_hw_slot(v.slot)) {
            emit(OP_MOV_RR, slot_to_hw(dst_slot), slot_to_hw(v.slot));
        } else {
            uint8_t s = as_hw(v, 0);
            if (is_hw_slot(dst_slot)) emit(OP_MOV_RR, slot_to_hw(dst_slot), s);
            else emit(OP_STORE_MEM, dst_slot, s);
        }
    }

    void store_xmm_val(uint8_t dst_slot, bool dst_is_xmm, Val v) {
        if (dst_is_xmm) {
            if (v.is_const) {
                int64_t imm = (v.type == TY_FLOAT) ? v.imm : std::bit_cast<int64_t>(static_cast<double>(v.imm));
                emit(OP_XLOAD_IMM, dst_slot, static_cast<uint64_t>(imm));
                return;
            }
            if (v.type != TY_FLOAT) {
                uint8_t gh = as_hw(v, 0);
                emit(OP_XI2F_R, dst_slot, gh);
                return;
            }
            if (v.is_xmm) {
                if (v.slot != dst_slot) emit(OP_XMOV_RR, dst_slot, v.slot);
            } else {
                emit(OP_XLOAD_MEM, dst_slot, v.slot);
            }
        } else {
            uint8_t xh = as_xmm(v, 0);
            emit(OP_XSTORE_MEM, dst_slot, xh);
        }
    }

    Val promote_to_float(Val v) {
        if (v.type == TY_FLOAT) return v;
        if (v.is_const) {
            double d = static_cast<double>(v.imm);
            return Val{0, true, std::bit_cast<int64_t>(d), -1, TY_FLOAT, false, false};
        }
        uint8_t xr = alloc_xtemp();
        uint8_t vh = as_hw(v, 0);
        emit(OP_XI2F_R, xr, vh);
        return Val{xr, false, 0, -1, TY_FLOAT, false, true};
    }

    Val promote_to_str(Val v) {
        if (v.type == TY_STR) return v;
        if (v.type == TY_STR8) {
            uint8_t dst = alloc_temp();
            uint8_t sh = as_hw(v, 1);
            uint8_t dh = dst_hw(dst, 0);
            emit(OP_CALL_I64_1, dh, sh, reinterpret_cast<uint64_t>(&gsl_bridge_str8_to_str));
            commit_dst(dst, dh);
            return Val{dst, false, 0, -1, TY_STR, false, false};
        }
        if (v.type == TY_FLOAT) {
            uint8_t dst = alloc_temp();
            uint8_t xr = as_xmm(v, 0);
            emit(OP_X2GP, 1, xr);
            uint8_t dh = dst_hw(dst, 0);
            emit(OP_CALL_I64_1, dh, 1, reinterpret_cast<uint64_t>(&gsl_bridge_f64_to_str));
            commit_dst(dst, dh);
            return Val{dst, false, 0, -1, TY_STR, false, false};
        }
        if (v.type == TY_BOOL) {
            const char* t = intern_str("True");
            const char* f = intern_str("False");
            uint8_t dst = alloc_temp();
            uint8_t dh = dst_hw(dst, 0);
            if (v.is_const) {
                std::string s = v.imm ? "True" : "False";
                return Val{0, true, pack_str8(s), -1, TY_STR8, false};
            }
            (void)t; (void)f;
        }
        uint8_t dst = alloc_temp();
        uint8_t ih = as_hw(v, 1);
        uint8_t dh = dst_hw(dst, 0);
        emit(OP_CALL_I64_1, dh, ih, reinterpret_cast<uint64_t>(&gsl_bridge_i64_to_str));
        commit_dst(dst, dh);
        return Val{dst, false, 0, -1, TY_STR, false, false};
    }

    bool parse_const_dict_key_at(size_t& idx, std::string& key_id, Val& out_val) const noexcept {
        if (idx >= toks.size()) return false;
        const Token& tk = toks[idx];
        if (tk.type == Tok::IntLit) {
            key_id = "i:" + std::to_string(tk.val);
            out_val = Val{0, true, tk.val, -1, TY_INT, (tk.val >= 0 && tk.val <= 0x7FFFFFFFLL)};
            ++idx;
            return true;
        }
        if (tk.type == Tok::True || tk.type == Tok::False) {
            key_id = "i:" + std::to_string(tk.val);
            out_val = Val{0, true, tk.val, -1, TY_BOOL, true};
            ++idx;
            return true;
        }
        if (tk.type == Tok::FloatLit) {
            uint64_t raw = static_cast<uint64_t>(tk.val);
            if ((raw << 1) == 0) raw = 0;
            key_id = "f:" + std::to_string(raw);
            out_val = Val{0, true, static_cast<int64_t>(raw), -1, TY_FLOAT};
            ++idx;
            return true;
        }
        if (tk.type == Tok::Minus && idx + 1 < toks.size()) {
            const Token& nt = toks[idx + 1];
            if (nt.type == Tok::IntLit) {
                int64_t v = -nt.val;
                key_id = "i:" + std::to_string(v);
                out_val = Val{0, true, v, -1, TY_INT, (v >= 0 && v <= 0x7FFFFFFFLL)};
                idx += 2;
                return true;
            }
            if (nt.type == Tok::FloatLit) {
                double d = -std::bit_cast<double>(nt.val);
                uint64_t raw = std::bit_cast<uint64_t>(d);
                if ((raw << 1) == 0) raw = 0;
                key_id = "f:" + std::to_string(raw);
                out_val = Val{0, true, static_cast<int64_t>(raw), -1, TY_FLOAT};
                idx += 2;
                return true;
            }
        }
        if (tk.type == Tok::StrLit) {
            key_id = "s:" + tk.text;
            if (tk.text.size() <= 8) {
                out_val = Val{0, true, pack_str8(tk.text), -1, TY_STR8};
            } else {
                out_val = Val{0, true, 0, -1, TY_STR};
            }
            ++idx;
            return true;
        }
        return false;
    }

    bool can_unroll_dict(const std::string& dict_name, size_t brace_pos,
                         std::unordered_set<std::string>& out_keys, bool& len_static) const {
        out_keys.clear();
        len_static = true;
        size_t i = brace_pos;
        if (i >= toks.size() || toks[i].type != Tok::LBrace) return false;
        ++i;
        while (i < toks.size() && toks[i].type != Tok::RBrace) {
            std::string kid; Val kv;
            if (!parse_const_dict_key_at(i, kid, kv)) return false;
            out_keys.insert(kid);
            if (out_keys.size() > 8) return false;
            if (i >= toks.size() || toks[i].type != Tok::Colon) return false;
            ++i;
            int pd = 0;
            while (i < toks.size()) {
                if (toks[i].type == Tok::LParen || toks[i].type == Tok::LBracket || toks[i].type == Tok::LBrace) ++pd;
                else if (toks[i].type == Tok::RParen || toks[i].type == Tok::RBracket) { if (pd > 0) --pd; }
                else if (toks[i].type == Tok::RBrace) { if (pd == 0) break; --pd; }
                else if (toks[i].type == Tok::Comma && pd == 0) { ++i; break; }
                ++i;
            }
        }
        if (i >= toks.size() || toks[i].type != Tok::RBrace) return false;
        ++i;

        int block_depth = 0;
        int cond_depth = 0;
        for (; i < toks.size(); ++i) {
            const Token& tk = toks[i];
            if (tk.type == Tok::Eof) break;
            if (tk.type == Tok::Def || tk.type == Tok::Class) {
                if (block_depth == 0 && ctx_stack.size() > 1) break;
                ++i;
                while (i < toks.size() && toks[i].type != Tok::Indent && toks[i].type != Tok::Eof) ++i;
                int d = (i < toks.size() && toks[i].type == Tok::Indent) ? 1 : 0;
                while (++i < toks.size() && d > 0) {
                    if (toks[i].type == Tok::Indent) ++d;
                    else if (toks[i].type == Tok::Dedent) --d;
                }
                --i;
                continue;
            }
            if (tk.type == Tok::If || tk.type == Tok::Elif || tk.type == Tok::Else ||
                tk.type == Tok::While || tk.type == Tok::For || tk.type == Tok::PFor) {
                ++cond_depth;
            }
            if (tk.type == Tok::Indent) ++block_depth;
            else if (tk.type == Tok::Dedent) {
                if (block_depth == 0 && ctx_stack.size() > 1) break;
                if (block_depth > 0) --block_depth;
                if (cond_depth > 0) --cond_depth;
            } else if (tk.type == Tok::Ident && tk.text == dict_name) {
                if (i > 0 && toks[i - 1].type == Tok::Dot) continue;
                Tok prev_t = (i > 0) ? toks[i - 1].type : Tok::Eof;
                Tok next_t = (i + 1 < toks.size()) ? toks[i + 1].type : Tok::Eof;
                if (i >= 2 && toks[i - 2].type == Tok::Len && prev_t == Tok::LParen && next_t == Tok::RParen) continue;
                if (prev_t == Tok::In && next_t != Tok::LBracket) {
                    size_t kb = (i >= 3 && toks[i - 2].type == Tok::Not) ? (i - 3) : (i - 2);
                    if (toks[kb].type == Tok::IntLit || toks[kb].type == Tok::StrLit ||
                        toks[kb].type == Tok::FloatLit || toks[kb].type == Tok::True || toks[kb].type == Tok::False) {
                        continue;
                    }
                    return false;
                }
                if (next_t == Tok::LBracket) {
                    size_t ki = i + 2;
                    std::string kid; Val kv;
                    if (!parse_const_dict_key_at(ki, kid, kv)) return false;
                    if (ki >= toks.size() || toks[ki].type != Tok::RBracket) return false;
                    if (!out_keys.count(kid)) {
                        if (cond_depth > 0) len_static = false;
                        out_keys.insert(kid);
                        if (out_keys.size() > 8) return false;
                    }
                    i = ki;
                    continue;
                }
                return false;
            }
        }
        return true;
    }

    Val apply_bias_sub(Val v, int64_t bias) {
        if (bias == 0) return v;
        if (v.is_const) return Val{0, true, v.imm - bias, -1};
        uint8_t dst = alloc_temp();
        uint8_t vh = as_hw(v, 0);
        uint8_t dh = dst_hw(dst, 0);
        if (dh != vh) emit(OP_MOV_RR, dh, vh);
        if (-bias >= -128 && -bias <= 127) emit(OP_ADD_RI8, dh, static_cast<uint8_t>(static_cast<int8_t>(-bias)));
        else emit(OP_ADD_RI32, dh, static_cast<uint32_t>(static_cast<int32_t>(-bias)));
        commit_dst(dst, dh);
        return Val{dst, false, 0, -1};
    }

    Val apply_bias_add(Val v, int64_t bias, ValType ty = TY_INT) {
        if (bias == 0) { v.type = ty; return v; }
        if (v.is_const) return Val{0, true, v.imm + bias, -1, ty};
        uint8_t dst = alloc_temp();
        uint8_t vh = as_hw(v, 0);
        uint8_t dh = dst_hw(dst, 0);
        if (dh != vh) emit(OP_MOV_RR, dh, vh);
        if (bias >= -128 && bias <= 127) emit(OP_ADD_RI8, dh, static_cast<uint8_t>(static_cast<int8_t>(bias)));
        else emit(OP_ADD_RI32, dh, static_cast<uint32_t>(static_cast<int32_t>(bias)));
        commit_dst(dst, dh);
        return Val{dst, false, 0, -1, ty};
    }

    void pre_allocate_hot_vars(FuncContext& fctx, size_t start_idx, bool is_main_scope) {
        std::unordered_map<std::string, uint64_t> scores;
        std::vector<bool> indent_is_loop;
        int loop_depth = 0;
        bool pending_loop = false;
        int block_depth = 0;

        for (size_t i = start_idx; i < toks.size(); ++i) {
            const Token& tk = toks[i];
            if (tk.type == Tok::Eof) break;
            if (is_main_scope && (tk.type == Tok::Def || tk.type == Tok::Class) && block_depth == 0) {
                ++i;
                while (i < toks.size() && toks[i].type != Tok::Indent && toks[i].type != Tok::Eof) ++i;
                int d = (i < toks.size() && toks[i].type == Tok::Indent) ? 1 : 0;
                while (++i < toks.size() && d > 0) {
                    if (toks[i].type == Tok::Indent) ++d;
                    else if (toks[i].type == Tok::Dedent) --d;
                }
                --i;
                continue;
            }
            if (tk.type == Tok::While || tk.type == Tok::For || tk.type == Tok::PFor) pending_loop = true;
            if (tk.type == Tok::Indent) {
                ++block_depth;
                indent_is_loop.push_back(pending_loop);
                if (pending_loop) ++loop_depth;
                pending_loop = false;
            } else if (tk.type == Tok::Dedent) {
                if (block_depth == 0 && !is_main_scope) break;
                --block_depth;
                if (!indent_is_loop.empty()) {
                    if (indent_is_loop.back()) --loop_depth;
                    indent_is_loop.pop_back();
                }
                if (block_depth == 0 && !is_main_scope) break;
            } else if (tk.type == Tok::Ident) {
                if (i + 1 < toks.size() && toks[i + 1].type == Tok::LParen) continue;
                if (i > 0 && toks[i - 1].type == Tok::Dot) continue;
                uint64_t w = 1ULL << std::min(loop_depth * 3, 18);
                scores[tk.text] += w;
            }
        }

        std::vector<std::pair<uint64_t, std::string>> ranked;
        ranked.reserve(scores.size());
        for (const auto& [name, sc] : scores) {
            if (!fctx.var_slots.count(name)) ranked.push_back({sc, name});
        }
        std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) {
            return a.first > b.first;
        });
        for (const auto& [sc, name] : ranked) {
            fctx.var_slots[name] = alloc_slot_from(fctx);
        }
    }

    size_t find_block_end(size_t start_idx) const noexcept {
        size_t i = start_idx;
        while (i < toks.size() && toks[i].type == Tok::Newline) ++i;
        if (i < toks.size() && toks[i].type == Tok::Indent) {
            int d = 1;
            ++i;
            while (i < toks.size() && d > 0) {
                if (toks[i].type == Tok::Indent) ++d;
                else if (toks[i].type == Tok::Dedent) --d;
                ++i;
            }
            return i;
        }
        while (i < toks.size() && toks[i].type != Tok::Newline && toks[i].type != Tok::Dedent && toks[i].type != Tok::Eof) ++i;
        return i;
    }

    void invalidate_u31_in_block(size_t start_idx, const std::string& exclude_var = "") {
        size_t end_idx = find_block_end(start_idx);
        for (size_t i = start_idx; i + 1 < end_idx; ++i) {
            if (toks[i].type == Tok::Ident && toks[i].text != exclude_var) {
                Tok nt = toks[i + 1].type;
                if (nt == Tok::Assign || nt == Tok::PlusAssign || nt == Tok::MinusAssign) {
                    auto it = ctx().var_slots.find(toks[i].text);
                    if (it != ctx().var_slots.end()) ctx().slot_u31[it->second] = false;
                    ctx().bounded_arr_var.erase(toks[i].text);
                }
            }
        }
    }

    bool is_proven_inbounds(Val idx, const std::string& arr_name) const noexcept {
        if (idx.is_const) {
            auto it = const_list_lens.find(arr_name);
            if (it != const_list_lens.end() && idx.imm >= 0 && idx.imm < it->second) return true;
        }
        if (!idx.is_const && !last_expr_ident.empty()) {
            auto it = ctx_stack.back().bounded_arr_var.find(last_expr_ident);
            if (it != ctx_stack.back().bounded_arr_var.end() && it->second == arr_name) return true;
        }
        return false;
    }

    int64_t parse_signed_int() {
        bool neg = match(Tok::Minus);
        int64_t v = advance().val;
        return neg ? -v : v;
    }

    void parse_struct_spec(uint8_t& elem_bits, int64_t& bias, uint8_t& arr_len) {
        elem_bits = 64; bias = 0; arr_len = 0;
        Token t = advance();
        if (t.type == Tok::Ident && t.text == "list") {
            match(Tok::LBracket);
            uint8_t dummy_len = 0;
            parse_struct_spec(elem_bits, bias, dummy_len);
            match(Tok::Comma);
            advance();
            match(Tok::Colon);
            arr_len = static_cast<uint8_t>(advance().val);
            match(Tok::RBracket);
            return;
        }
        if (t.type == Tok::Ident && t.text == "bool") {
            elem_bits = 1; return;
        }
        if (t.type == Tok::IntCast || (t.type == Tok::Ident && t.text == "int")) {
            if (match(Tok::LBracket)) {
                int64_t mn = 0, mx = 0;
                while (peek().type != Tok::RBracket && peek().type != Tok::Eof) {
                    std::string key = advance().text;
                    match(Tok::Colon);
                    int64_t val = parse_signed_int();
                    if (key == "min") mn = val;
                    else if (key == "max") mx = val;
                    match(Tok::Comma);
                }
                match(Tok::RBracket);
                uint64_t span = static_cast<uint64_t>(mx - mn) + 1ULL;
                elem_bits = static_cast<uint8_t>(std::bit_width(span > 1 ? span - 1 : 1));
                bias = mn;
            }
        }
    }

    void compile_struct(int cls_idx) {
        advance();
        advance();
        match(Tok::LParen);
        while (peek().type != Tok::RParen && peek().type != Tok::Eof) advance();
        match(Tok::RParen);
        match(Tok::Colon);
        skip_newlines();
        if (!match(Tok::Indent)) return;

        ClassInfo& ci = classes[cls_idx];
        ci.is_struct = true;
        ci.total_slots = 0; // __struct__ packs from slot 0 with no __dict__ overhead
        while (peek().type != Tok::Dedent && peek().type != Tok::Eof) {
            if (peek().type == Tok::Newline) { advance(); continue; }
            if (match(Tok::Pass)) { skip_newlines(); continue; }

            advance();
            match(Tok::Dot);
            std::string fname = advance().text;
            match(Tok::Colon);

            uint8_t ebits = 64, arr_len = 0;
            int64_t bias = 0;
            parse_struct_spec(ebits, bias, arr_len);

            uint16_t needed_bits = (arr_len > 0) ? static_cast<uint16_t>(ebits * arr_len) : ebits;
            if (needed_bits <= 64) {
                if (ci.cur_pack_slot < 0 || ci.next_pack_bit + needed_bits > 64) {
                    ci.cur_pack_slot = ci.total_slots++;
                    ci.next_pack_bit = 0;
                }
                ClassField f{};
                f.name     = fname;
                f.kind     = (arr_len > 0) ? FLD_PBIT_ARR : FLD_BIT;
                f.slot_off = static_cast<uint8_t>(ci.cur_pack_slot);
                f.bit_pos  = ci.next_pack_bit;
                f.bit_cnt  = ebits;
                f.arr_len  = arr_len;
                f.bias     = bias;
                ci.fields.push_back(std::move(f));
                ci.next_pack_bit += static_cast<uint8_t>(needed_bits);
                ci.total_struct_bits += needed_bits;
            } else {
                ClassField f{};
                f.name     = fname;
                f.kind     = (arr_len > 0) ? FLD_ARR : FLD_WORD;
                f.slot_off = ci.total_slots;
                f.arr_len  = arr_len;
                f.bias     = bias;
                ci.total_slots += (arr_len > 0 ? arr_len : 1);
                ci.fields.push_back(std::move(f));
            }
            skip_newlines();
        }
        match(Tok::Dedent);
    }

    ClassField& get_or_add_field(int cls_idx, const std::string& fname) {
        ClassInfo& ci = classes[cls_idx];
        int fi = ci.find_field(fname);
        if (fi >= 0) return ci.fields[fi];
        ClassField f{};
        f.name = fname;
        f.kind = FLD_WORD;
        f.slot_off = ci.total_slots++;
        ci.fields.push_back(std::move(f));
        return ci.fields.back();
    }

    void prescan_class_fields(int cls_idx, size_t body_start) {
        size_t i = body_start;
        int d = 1;
        while (i < toks.size() && d > 0) {
            if (toks[i].type == Tok::Indent) ++d;
            else if (toks[i].type == Tok::Dedent) --d;
            else if (toks[i].type == Tok::Ident && toks[i].text == "self" &&
                     i + 3 < toks.size() && toks[i + 1].type == Tok::Dot &&
                     toks[i + 2].type == Tok::Ident &&
                     (toks[i + 3].type == Tok::Assign || toks[i + 3].type == Tok::PlusAssign || toks[i + 3].type == Tok::MinusAssign)) {
                get_or_add_field(cls_idx, toks[i + 2].text);
            }
            ++i;
        }
    }

    void compile_class() {
        advance();
        std::string cname = advance().text;
        int parent_idx = -1;
        if (match(Tok::LParen)) {
            if (peek().type == Tok::Ident) {
                parent_idx = find_class(advance().text);
            }
            while (peek().type != Tok::RParen && peek().type != Tok::Eof) advance();
            match(Tok::RParen);
        }
        match(Tok::Colon);
        int cls_idx = static_cast<int>(classes.size());
        ClassInfo ci;
        ci.name = cname;
        ci.parent_cls = parent_idx;
        if (parent_idx >= 0) {
            ci.total_slots = classes[parent_idx].total_slots;
            ci.fields      = classes[parent_idx].fields;
            ci.methods     = classes[parent_idx].methods;
        }
        classes.push_back(std::move(ci));
        class_aliases[cname] = cls_idx;

        skip_newlines();
        if (match(Tok::Indent)) {
            if (peek().type != Tok::Def || peek(1).text != "__struct__") {
                prescan_class_fields(cls_idx, cur);
            }
            while (peek().type != Tok::Dedent && peek().type != Tok::Eof) {
                if (peek().type == Tok::Newline) { advance(); continue; }
                if (peek().type == Tok::Def) {
                    if (peek(1).text == "__struct__") compile_struct(cls_idx);
                    else compile_def(cls_idx);
                } else {
                    advance();
                }
            }
            match(Tok::Dedent);
        }
    }

    void compile_def(int owner_cls) {
        advance();
        std::string fname = advance().text;
        size_t fid = funcs.size();
        funcs.emplace_back();
        if (engine_ptr) engine_ptr->ensure_fn_slot(fid);

        FuncContext fctx;
        fctx.fn_id = fid;
        fctx.self_cls = owner_cls;

        match(Tok::LParen);
        std::vector<ParamInfo> params;
        uint8_t pcount = 0;
        while (peek().type != Tok::RParen && peek().type != Tok::Eof) {
            std::string pname = advance().text;
            int pcls = (pcount == 0 && owner_cls >= 0) ? owner_cls : -1;
            ValType pty = TY_INT;
            if (match(Tok::Colon)) {
                Token ty_tok = advance();
                if (ty_tok.type == Tok::FloatCast || ty_tok.text == "float") pty = TY_FLOAT;
                else if (ty_tok.type == Tok::StrCast) pty = TY_STR;
                else if (ty_tok.text == "dict") pty = TY_DICT;
                else if (ty_tok.text == "list") pty = TY_LIST;
                else if (ty_tok.text == "bool") pty = TY_BOOL;
                else {
                    int ci = find_class(ty_tok.text);
                    if (ci >= 0) pcls = ci;
                }
                if (match(Tok::LBracket)) {
                    int d = 1;
                    while (d > 0 && peek().type != Tok::Eof) {
                        if (peek().type == Tok::LBracket) ++d;
                        else if (peek().type == Tok::RBracket) --d;
                        advance();
                    }
                }
            }

            bool has_def = false;
            Val def_v{};
            if (match(Tok::Assign)) {
                has_def = true;
                bool neg = match(Tok::Minus);
                Token dt = advance();
                if (dt.type == Tok::IntLit) {
                    int64_t v = neg ? -dt.val : dt.val;
                    def_v = Val{0, true, v, -1, TY_INT, (v >= 0 && v <= 0x7FFFFFFFLL)};
                    if (pty == TY_INT) pty = TY_INT;
                } else if (dt.type == Tok::FloatLit) {
                    double d = std::bit_cast<double>(dt.val);
                    if (neg) d = -d;
                    def_v = Val{0, true, std::bit_cast<int64_t>(d), -1, TY_FLOAT};
                    pty = TY_FLOAT;
                } else if (dt.type == Tok::True || dt.type == Tok::False) {
                    def_v = Val{0, true, dt.val, -1, TY_BOOL, true};
                    pty = TY_BOOL;
                } else if (dt.type == Tok::None) {
                    def_v = Val{0, true, 0, -1, TY_NONE, true};
                    pty = TY_NONE;
                } else if (dt.type == Tok::StrLit) {
                    const char* sp = intern_str(dt.text);
                    def_v = Val{0, true, reinterpret_cast<int64_t>(sp), -1, TY_STR};
                    // Store string defaults as TY_STR so any string length (<=8 or >8) works seamlessly
                    def_v.imm = static_cast<int64_t>(dt.text.size());
                    def_v.slot = 1; // flag in default_val: slot=1 means StrLit interned at imm_str below
                    def_v.cls_idx = static_cast<int>(string_arena.size() - 1);
                    pty = TY_STR;
                }
            }

            uint8_t s = alloc_slot_from(fctx);
            fctx.var_slots[pname] = s;
            fctx.var_defined.insert(pname);
            fctx.var_types[pname] = pty;
            if (pcls >= 0) fctx.var_cls[pname] = pcls;
            params.push_back(ParamInfo{pname, pty, pcls, has_def, def_v});
            ++pcount;
            match(Tok::Comma);
        }
        match(Tok::RParen);

        int ret_cls = -1;
        ValType ret_ty = TY_INT;
        if (match(Tok::Arrow)) {
            Token rt = advance();
            if (rt.type == Tok::FloatCast || rt.text == "float") ret_ty = TY_FLOAT;
            else if (rt.type == Tok::StrCast) ret_ty = TY_STR;
            else if (rt.text == "dict") ret_ty = TY_DICT;
            else if (rt.text == "list") ret_ty = TY_LIST;
            else if (rt.text == "bool") ret_ty = TY_BOOL;
            else ret_cls = find_class(rt.text);
        }
        match(Tok::Colon);
        skip_newlines();

        func_params[fid] = params;
        if (owner_cls >= 0) {
            int existing = classes[owner_cls].find_method(fname);
            if (existing >= 0) {
                classes[owner_cls].methods[existing] = {fname, fid, ret_cls, ret_ty};
            } else {
                classes[owner_cls].methods.push_back({fname, fid, ret_cls, ret_ty});
            }
        } else {
            func_ids[fname] = fid;
            func_ret_cls[fname] = ret_cls;
            func_ret_type[fname] = ret_ty;
        }

        pre_allocate_hot_vars(fctx, cur, false);
        ctx_stack.push_back(std::move(fctx));
        for (uint8_t p = 0; p < pcount && p < 7; ++p) {
            if (params[p].type == TY_FLOAT) {
                auto [xs, is_xr] = get_xmm_var(params[p].name);
                if (is_xr) emit(OP_XLOAD_MEM, xs, p);
                else { emit(OP_XLOAD_MEM, 0, p); emit(OP_XSTORE_MEM, xs, 0); }
            } else {
                emit(OP_LOAD_MEM, HW_VAR_REGS[p], p);
            }
        }
        compile_block();
        emit(OP_RET_VOID);
        ctx_stack.pop_back();
    }

    void emit_field_set_const(uint8_t ptr_hw, ClassField& fld, Val val) {
        fld.val_type = val.type;
        Val bv = apply_bias_sub(val, fld.bias);
        uint8_t vh = as_hw(bv, 1);
        if (fld.kind == FLD_BIT) {
            uint64_t mask = (fld.bit_cnt >= 64) ? ~0ULL : ((1ULL << fld.bit_cnt) - 1ULL);
            emit(OP_SET_BIT_CONST, ptr_hw, fld.slot_off, fld.bit_pos, mask, vh);
        } else {
            emit(OP_STORE_PTR_OFF, ptr_hw, fld.slot_off, vh);
        }
    }

    void compile_block() {
        skip_newlines();
        if (!match(Tok::Indent)) {
            statement();
            return;
        }
        while (peek().type != Tok::Dedent && peek().type != Tok::Eof) {
            if (peek().type == Tok::Newline) { advance(); continue; }
            statement();
            skip_newlines();
        }
        match(Tok::Dedent);
    }

    size_t ensure_native_module(const std::string& mname) {
        auto it = loaded_modules.find(mname);
        if (it != loaded_modules.end()) return it->second;
        ModuleInfo mi;
        mi.name = mname;
        mi.is_native = true;
        size_t idx = modules.size();
        modules.push_back(std::move(mi));
        loaded_modules[mname] = idx;
        return idx;
    }

    int load_user_module(const std::string& mname) {
        auto it = loaded_modules.find(mname);
        if (it != loaded_modules.end()) return static_cast<int>(it->second);

        std::string path = script_dir + "/" + mname + ".gsl";
        std::ifstream file(path);
        if (!file.is_open()) {
            file.open(mname + ".gsl");
            if (!file.is_open()) {
                funcs[ctx().fn_id].warnings.push_back(
                    "[Geemeth Warning] ModuleNotFoundError: No module named '" + mname + "'");
                return -1;
            }
        }
        std::stringstream ss;
        ss << file.rdbuf();
        Lexer lex(ss.str());
        std::vector<Token> mod_toks = lex.tokenize();

        size_t init_fid = funcs.size();
        funcs.emplace_back();
        if (engine_ptr) engine_ptr->ensure_fn_slot(init_fid);

        int64_t* mod_ctx = new int64_t[256]();
        module_frames.push_back(mod_ctx);

        size_t mod_idx = modules.size();
        modules.emplace_back();
        loaded_modules[mname] = mod_idx;

        auto saved_toks = std::move(toks);
        size_t saved_cur = cur;
        auto saved_func_ids = func_ids;
        auto saved_ret_cls  = func_ret_cls;
        auto saved_ret_type = func_ret_type;

        toks = std::move(mod_toks);
        cur  = 0;

        FuncContext mctx;
        mctx.fn_id = init_fid;
        mctx.var_slots["__name__"] = alloc_slot_from(mctx);
        mctx.var_defined.insert("__name__");
        mctx.var_types["__name__"] = TY_STR8;
        pre_allocate_hot_vars(mctx, 0, true);
        ctx_stack.push_back(std::move(mctx));
        store_val_to_slot(ctx().var_slots["__name__"], Val{0, true, pack_str8(mname), -1, TY_STR8});

        skip_newlines();
        while (peek().type != Tok::Eof) {
            statement();
            skip_newlines();
        }
        // Flush top-level module var registers (R12..RDI) into mod_ctx[0..6]
        for (const auto& [vname, vslot] : ctx().var_slots) {
            if (is_hw_slot(vslot)) {
                ValType vt = ctx().var_types.count(vname) ? ctx().var_types[vname] : TY_INT;
                if (vt == TY_FLOAT && ctx().xmm_var_slots.count(vname)) {
                    uint8_t xs = ctx().xmm_var_slots[vname];
                    if (xs >= 6 && xs <= 15) emit(OP_XSTORE_MEM, vslot, xs);
                } else {
                    emit(OP_STORE_MEM, vslot, slot_to_hw(vslot));
                }
            } else if (ctx().var_types.count(vname) && ctx().var_types[vname] == TY_FLOAT && ctx().xmm_var_slots.count(vname)) {
                uint8_t xs = ctx().xmm_var_slots[vname];
                if (xs >= 6 && xs <= 15) emit(OP_XSTORE_MEM, vslot, xs);
            }
        }
        emit(OP_RET_VOID);

        ModuleInfo& mi = modules[mod_idx];
        mi.name      = mname;
        mi.is_native = false;
        mi.mod_ctx   = mod_ctx;
        mi.var_slots = ctx().var_slots;
        mi.var_types = ctx().var_types;
        mi.var_cls   = ctx().var_cls;
        for (const auto& [fn_n, fid] : func_ids) {
            if (!saved_func_ids.count(fn_n)) mi.funcs[fn_n] = fid;
        }
        for (int ci = 0; ci < static_cast<int>(classes.size()); ++ci) {
            mi.classes[classes[ci].name] = ci;
        }

        ctx_stack.pop_back();
        func_ids      = std::move(saved_func_ids);
        func_ret_cls  = std::move(saved_ret_cls);
        func_ret_type = std::move(saved_ret_type);
        toks = std::move(saved_toks);
        cur  = saved_cur;

        // Emit one-time module init call in the importer
        if (engine_ptr) {
            uint64_t fn_slot_addr = engine_ptr->ensure_fn_slot(init_fid);
            uint8_t tmp = alloc_temp();
            uint8_t dh = dst_hw(tmp, 0);
            uint8_t ah = as_hw(Val{0, true, static_cast<int64_t>(fn_slot_addr)}, 1);
            uint8_t bh = as_hw(Val{0, true, reinterpret_cast<int64_t>(mod_ctx)}, 2);
            emit(OP_CALL_I64_2, dh, ah, bh, reinterpret_cast<uint64_t>(&gsl_bridge_call_fn_ctx));
        }
        return static_cast<int>(mod_idx);
    }

    // Implemented in frontend_stmt.hpp
    bool analyze_for_parallel(size_t body_pos, const std::string& loop_var, bool explicit_pfor,
                              std::vector<std::string>& captures, std::vector<std::string>& reductions,
                              size_t& body_end_out) const;
    void compile_pfor_worker(size_t body_pos, const std::string& loop_var, bool loop_u31,
                             Val start_val, Val stop_val,
                             const std::vector<std::string>& captures,
                             const std::vector<std::string>& reductions);
    void statement();
    void parse_list_literal_consts(std::vector<int64_t>& out);
    void patch_jump_target(uint32_t line_idx, uint32_t target_line);
    uint32_t compile_cond_jump(bool jump_if_true, uint32_t target_line);

    // Implemented in frontend_expr.hpp
    Val emit_native_module_call(const std::string& mod_name, const std::string& mname,
                                const std::vector<Val>& args, int target_slot, bool target_is_xmm);
    Val emit_call_to_fid(size_t fid, const std::vector<Val>& pos_args,
                         const std::vector<std::pair<std::string, Val>>& kw_args,
                         int target_slot, bool target_is_xmm, int rcls, ValType rty);
    Val expr(int target_slot = -1, bool target_is_xmm = false);
    Val ternary(int target_slot = -1, bool target_is_xmm = false);
    Val logic_or(int target_slot = -1, bool target_is_xmm = false);
    Val logic_and(int target_slot = -1, bool target_is_xmm = false);
    Val logic_not(int target_slot = -1);
    Val comparison(int target_slot = -1);
    Val additive(int target_slot = -1, bool target_is_xmm = false);
    Val multiplicative(int target_slot = -1, bool target_is_xmm = false);
    Val unary(int target_slot = -1, bool target_is_xmm = false);
    Val power(int target_slot = -1, bool target_is_xmm = false);
    Val emit_method_call(Val obj, const std::string& obj_name, const std::string& mname, int target_slot);
    Val postfix(int target_slot = -1);
    Val primary(int target_slot = -1, bool target_is_xmm = false);

public:
    std::vector<FunctionUnit> funcs;

    explicit Compiler(std::vector<Token> tokens, std::string base_dir = ".")
        : toks(std::move(tokens)), script_dir(std::move(base_dir)) {
        funcs.emplace_back();
        ctx_stack.push_back(FuncContext{0});
    }
    ~Compiler() {
        for (char* p : string_arena) delete[] p;
        for (int64_t* mf : module_frames) delete[] mf;
    }

    void compile(ExecutionEngine& engine) {
        engine_ptr = &engine;
        engine_ptr->ensure_fn_slot(0);
        auto& c0 = ctx_stack[0];
        c0.var_slots["__name__"] = alloc_slot_from(c0);
        c0.var_defined.insert("__name__");
        c0.var_types["__name__"] = TY_STR8;
        pre_allocate_hot_vars(c0, 0, true);
        store_val_to_slot(c0.var_slots["__name__"], Val{0, true, pack_str8("__main__"), -1, TY_STR8});
        skip_newlines();
        while (peek().type != Tok::Eof) {
            statement();
            skip_newlines();
        }
        emit(OP_RET_VOID);
    }
};

} // namespace Geemeth