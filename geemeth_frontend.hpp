#pragma once
#include "geemeth_runtime.hpp"
#include <algorithm>
#include <cctype>
#include <climits>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace Geemeth {

enum class Tok : uint8_t {
    Eof = 0, Newline, Indent, Dedent,
    Ident, IntLit, StrLit,
    Def, Return, Pass, While, For, In, Range, If, Elif, Else, Break,
    True, False, And, Or, Not,
    Print, Input, IntCast,
    Assign, PlusAssign, MinusAssign,
    Plus, Minus, Star, Slash, Percent,
    Eq, Ne, Lt, Le, Gt, Ge,
    Arrow, Colon, Comma, LParen, RParen
};

struct Token {
    Tok type{Tok::Eof};
    std::string text;
    int64_t val{0};
};

class Lexer {
    std::string src;
    size_t pos{0};

    char peek(size_t off = 0) const noexcept { return (pos + off < src.size()) ? src[pos + off] : '\0'; }
    char advance() noexcept { return pos < src.size() ? src[pos++] : '\0'; }
    bool match(char c) noexcept { if (peek() == c) { advance(); return true; } return false; }

public:
    explicit Lexer(std::string source) : src(std::move(source)) {}

    std::vector<Token> tokenize() {
        std::vector<Token> toks;
        std::vector<int> indent_stack{0};
        bool at_line_start = true;

        while (pos < src.size()) {
            if (at_line_start) {
                int spaces = 0;
                while (peek() == ' ' || peek() == '\t') spaces += (advance() == '\t') ? 4 : 1;
                if (peek() == '#') while (peek() != '\n' && peek() != '\0') advance();
                if (peek() == '\r' || peek() == '\n') {
                    if (peek() == '\r') advance();
                    if (peek() == '\n') advance();
                    continue;
                }
                at_line_start = false;
                if (peek() == '\0') break;

                if (spaces > indent_stack.back()) {
                    indent_stack.push_back(spaces);
                    toks.push_back({Tok::Indent, "", 0});
                } else if (spaces < indent_stack.back()) {
                    while (indent_stack.size() > 1 && indent_stack.back() > spaces) {
                        indent_stack.pop_back();
                        toks.push_back({Tok::Dedent, "", 0});
                    }
                }
            }

            while (peek() == ' ' || peek() == '\t' || peek() == '\r') advance();
            char c = advance();
            if (c == '\0') break;
            if (c == '\n') { at_line_start = true; toks.push_back({Tok::Newline, "\n", 0}); continue; }
            if (c == '#')  { while (peek() != '\n' && peek() != '\0') advance(); continue; }

            if (c == '"' || c == '\'') {
                char q = c; size_t st = pos;
                while (peek() != q && peek() != '\0' && peek() != '\n') advance();
                std::string s = src.substr(st, pos - st);
                if (peek() == q) advance();
                toks.push_back({Tok::StrLit, s, 0});
                continue;
            }

            if (c == '+') { toks.push_back(match('=') ? Token{Tok::PlusAssign, "+=", 0} : Token{Tok::Plus, "+", 0}); continue; }
            if (c == '-') { toks.push_back(match('>') ? Token{Tok::Arrow, "->", 0} : match('=') ? Token{Tok::MinusAssign, "-=", 0} : Token{Tok::Minus, "-", 0}); continue; }
            if (c == '*') { toks.push_back({Tok::Star, "*", 0}); continue; }
            if (c == '/') { if (match('/')) {} toks.push_back({Tok::Slash, "/", 0}); continue; }
            if (c == '%') { toks.push_back({Tok::Percent, "%", 0}); continue; }
            if (c == ':') { toks.push_back({Tok::Colon, ":", 0}); continue; }
            if (c == ',') { toks.push_back({Tok::Comma, ",", 0}); continue; }
            if (c == '(') { toks.push_back({Tok::LParen, "(", 0}); continue; }
            if (c == ')') { toks.push_back({Tok::RParen, ")", 0}); continue; }
            if (c == '=') { toks.push_back(match('=') ? Token{Tok::Eq, "==", 0} : Token{Tok::Assign, "=", 0}); continue; }
            if (c == '!') { if (match('=')) toks.push_back({Tok::Ne, "!=", 0}); continue; }
            if (c == '<') { toks.push_back(match('=') ? Token{Tok::Le, "<=", 0} : Token{Tok::Lt, "<", 0}); continue; }
            if (c == '>') { toks.push_back(match('=') ? Token{Tok::Ge, ">=", 0} : Token{Tok::Gt, ">", 0}); continue; }

            if (std::isdigit(static_cast<unsigned char>(c))) {
                int64_t v = c - '0';
                while (std::isdigit(static_cast<unsigned char>(peek()))) v = v * 10 + (advance() - '0');
                toks.push_back({Tok::IntLit, "", v});
                continue;
            }

            if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
                size_t start = pos - 1;
                while (std::isalnum(static_cast<unsigned char>(peek())) || peek() == '_') advance();
                std::string s = src.substr(start, pos - start);
                if (s == "def")         toks.push_back({Tok::Def, s, 0});
                else if (s == "return") toks.push_back({Tok::Return, s, 0});
                else if (s == "pass")   toks.push_back({Tok::Pass, s, 0});
                else if (s == "while")  toks.push_back({Tok::While, s, 0});
                else if (s == "for")    toks.push_back({Tok::For, s, 0});
                else if (s == "in")     toks.push_back({Tok::In, s, 0});
                else if (s == "range")  toks.push_back({Tok::Range, s, 0});
                else if (s == "if")     toks.push_back({Tok::If, s, 0});
                else if (s == "elif")   toks.push_back({Tok::Elif, s, 0});
                else if (s == "else")   toks.push_back({Tok::Else, s, 0});
                else if (s == "break")  toks.push_back({Tok::Break, s, 0});
                else if (s == "True")   toks.push_back({Tok::True, s, 1});
                else if (s == "False")  toks.push_back({Tok::False, s, 0});
                else if (s == "and")    toks.push_back({Tok::And, s, 0});
                else if (s == "or")     toks.push_back({Tok::Or, s, 0});
                else if (s == "not")    toks.push_back({Tok::Not, s, 0});
                else if (s == "print")  toks.push_back({Tok::Print, s, 0});
                else if (s == "input")  toks.push_back({Tok::Input, s, 0});
                else if (s == "int")    toks.push_back({Tok::IntCast, s, 0});
                else toks.push_back({Tok::Ident, s, 0});
                continue;
            }
        }
        while (indent_stack.size() > 1) {
            indent_stack.pop_back();
            toks.push_back({Tok::Dedent, "", 0});
        }
        toks.push_back({Tok::Eof, "", 0});
        return toks;
    }
};

struct Val {
    uint8_t slot{0};
    bool    is_const{false};
    int64_t imm{0};
};

struct FuncContext {
    size_t fn_id{0};
    std::unordered_map<std::string, uint8_t> var_slots;
    uint8_t next_var_slot{0};
    uint8_t next_temp_slot{128};
    std::vector<uint32_t> break_stack;
};

class Compiler {
    static constexpr uint8_t HW_VAR_REGS[7]  = { 12, 13, 14, 15, 5, 6, 7 }; // R12..R15, RBP, RSI, RDI
    static constexpr uint8_t HW_TEMP_REGS[4] = { 8, 9, 10, 11 };           // R8..R11

    std::vector<Token> toks;
    size_t cur{0};
    std::unordered_map<std::string, size_t> func_ids;
    std::vector<FuncContext> ctx_stack;
    std::vector<char*> string_arena;
    ExecutionEngine* engine_ptr{nullptr};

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

    uint8_t get_var(const std::string& name) {
        auto& m = ctx().var_slots;
        auto it = m.find(name);
        if (it != m.end()) return it->second;
        uint8_t s = ctx().next_var_slot++;
        m[name] = s;
        return s;
    }

    uint8_t alloc_temp() {
        if (ctx().next_temp_slot >= 190) ctx().next_temp_slot = 128;
        return ctx().next_temp_slot++;
    }
    void reset_temps() noexcept { ctx().next_temp_slot = 128; }

    const char* intern_str(const std::string& s) {
        char* p = new char[s.size() + 1];
        std::memcpy(p, s.c_str(), s.size() + 1);
        string_arena.push_back(p);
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
        if (is_hw_slot(v.slot)) return slot_to_hw(v.slot);
        emit(OP_LOAD_MEM, fallback_hw, v.slot);
        return fallback_hw;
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
        if (v.slot == dst_slot) return;
        if (is_hw_slot(dst_slot) && is_hw_slot(v.slot)) {
            emit(OP_MOV_RR, slot_to_hw(dst_slot), slot_to_hw(v.slot));
        } else {
            uint8_t s = as_hw(v, 0);
            if (is_hw_slot(dst_slot)) emit(OP_MOV_RR, slot_to_hw(dst_slot), s);
            else emit(OP_STORE_MEM, dst_slot, s);
        }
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
            if (is_main_scope && tk.type == Tok::Def && block_depth == 0) {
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
            if (tk.type == Tok::While || tk.type == Tok::For) pending_loop = true;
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
            fctx.var_slots[name] = fctx.next_var_slot++;
        }
    }

public:
    std::vector<FunctionUnit> funcs;

    explicit Compiler(std::vector<Token> tokens) : toks(std::move(tokens)) {
        funcs.emplace_back();
        ctx_stack.push_back(FuncContext{0});
    }
    ~Compiler() { for (char* p : string_arena) delete[] p; }

    void compile(ExecutionEngine& engine) {
        engine_ptr = &engine;
        pre_allocate_hot_vars(ctx_stack[0], 0, true);
        skip_newlines();
        while (peek().type != Tok::Eof) {
            statement();
            skip_newlines();
        }
        emit(OP_RET_VOID);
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

    void statement() {
        reset_temps();
        skip_newlines();
        Tok t = peek().type;

        if (t == Tok::Def) {
            advance();
            std::string fname = advance().text;
            size_t fid = funcs.size();
            funcs.emplace_back();
            func_ids[fname] = fid;

            FuncContext fctx;
            fctx.fn_id = fid;

            match(Tok::LParen);
            uint8_t pcount = 0;
            while (peek().type != Tok::RParen && peek().type != Tok::Eof) {
                std::string pname = advance().text;
                if (match(Tok::Colon)) advance();
                uint8_t s = fctx.next_var_slot++;
                fctx.var_slots[pname] = s;
                ++pcount;
                match(Tok::Comma);
            }
            match(Tok::RParen);
            if (match(Tok::Arrow)) advance();
            match(Tok::Colon);
            skip_newlines();

            pre_allocate_hot_vars(fctx, cur, false);
            ctx_stack.push_back(std::move(fctx));
            for (uint8_t p = 0; p < pcount && p < 7; ++p) {
                emit(OP_LOAD_MEM, HW_VAR_REGS[p], p);
            }
            compile_block();
            emit(OP_RET_VOID);
            ctx_stack.pop_back();
            return;
        }

        if (match(Tok::Return)) {
            if (peek().type == Tok::Newline || peek().type == Tok::Dedent || peek().type == Tok::Eof) {
                emit(OP_RET_VOID);
            } else {
                Val r = expr();
                uint8_t rh = as_hw(r, 0);
                emit(OP_RET_VAL, rh);
            }
            return;
        }

        if (match(Tok::Pass)) return;

        if (match(Tok::While)) {
            size_t cond_tok_pos = cur;
            uint32_t entry_guard = compile_cond_jump(false, 0);
            match(Tok::Colon);

            uint32_t loop_body = static_cast<uint32_t>(lines().size());
            size_t break_mark = ctx().break_stack.size();
            compile_block();

            size_t after_body_pos = cur;
            reset_temps();
            cur = cond_tok_pos;
            compile_cond_jump(true, loop_body);
            cur = after_body_pos;

            uint32_t exit_line = static_cast<uint32_t>(lines().size());
            patch_jump_target(entry_guard, exit_line);

            while (ctx().break_stack.size() > break_mark) {
                patch_jump_target(ctx().break_stack.back(), exit_line);
                ctx().break_stack.pop_back();
            }
            return;
        }

        if (match(Tok::For)) {
            std::string var_name = advance().text;
            uint8_t r_var = get_var(var_name);
            match(Tok::In); match(Tok::Range); match(Tok::LParen);

            Val e1 = expr();
            uint8_t stop_slot = ctx().next_var_slot++;
            if (match(Tok::Comma)) {
                store_val_to_slot(r_var, e1);
                store_val_to_slot(stop_slot, expr());
            } else {
                store_val_to_slot(r_var, Val{0, true, 0});
                store_val_to_slot(stop_slot, e1);
            }
            match(Tok::RParen); match(Tok::Colon);

            uint8_t vh = as_hw(Val{r_var, false, 0}, 0);
            uint8_t sh = as_hw(Val{stop_slot, false, 0}, 1);
            uint32_t entry_guard = emit(OP_CMP_JGE, vh, sh, 0);

            uint32_t loop_body = static_cast<uint32_t>(lines().size());
            size_t break_mark = ctx().break_stack.size();
            compile_block();

            if (is_hw_slot(r_var)) {
                emit(OP_ADD_RI8, slot_to_hw(r_var), 1);
            } else {
                emit(OP_ADD_MEM_I8, r_var, 1);
            }
            vh = as_hw(Val{r_var, false, 0}, 0);
            sh = as_hw(Val{stop_slot, false, 0}, 1);
            emit(OP_CMP_JL, vh, sh, loop_body);

            uint32_t exit_line = static_cast<uint32_t>(lines().size());
            patch_jump_target(entry_guard, exit_line);

            while (ctx().break_stack.size() > break_mark) {
                patch_jump_target(ctx().break_stack.back(), exit_line);
                ctx().break_stack.pop_back();
            }
            return;
        }

        if (match(Tok::If)) {
            std::vector<uint32_t> end_jmps;
            while (true) {
                uint32_t jf = compile_cond_jump(false, 0);
                match(Tok::Colon);

                compile_block();
                skip_newlines();

                if (peek().type == Tok::Elif || peek().type == Tok::Else) {
                    end_jmps.push_back(emit(OP_JMP, 0));
                }
                patch_jump_target(jf, static_cast<uint32_t>(lines().size()));

                if (match(Tok::Elif)) continue;
                if (match(Tok::Else)) {
                    match(Tok::Colon);
                    compile_block();
                }
                break;
            }
            uint32_t end_line = static_cast<uint32_t>(lines().size());
            for (uint32_t j : end_jmps) patch_jump_target(j, end_line);
            return;
        }

        if (match(Tok::Break)) {
            ctx().break_stack.push_back(emit(OP_JMP, 0));
            return;
        }

        if (match(Tok::Print)) {
            match(Tok::LParen);
            bool first = true;
            while (peek().type != Tok::RParen && peek().type != Tok::Eof) {
                if (!first) emit(OP_CALL_VOID, reinterpret_cast<uint64_t>(&gsl_bridge_print_sp));
                first = false;
                if (peek().type == Tok::StrLit) {
                    const char* sp = intern_str(advance().text);
                    emit(OP_PRINT_STR, reinterpret_cast<uint64_t>(sp), reinterpret_cast<uint64_t>(&gsl_bridge_print_str));
                } else {
                    Val v = expr();
                    uint8_t vh = as_hw(v, 0);
                    emit(OP_PRINT_I64, vh, reinterpret_cast<uint64_t>(&gsl_bridge_print_i64));
                }
                match(Tok::Comma);
            }
            match(Tok::RParen);
            emit(OP_CALL_VOID, reinterpret_cast<uint64_t>(&gsl_bridge_print_nl));
            return;
        }

        if (t == Tok::Ident && peek(1).type == Tok::Assign) {
            std::string name = advance().text;
            advance();
            uint8_t dst = get_var(name);
            Val v = expr(dst);
            store_val_to_slot(dst, v);
            return;
        }

        if (t == Tok::Ident && (peek(1).type == Tok::PlusAssign || peek(1).type == Tok::MinusAssign)) {
            bool is_sub = (peek(1).type == Tok::MinusAssign);
            std::string name = advance().text;
            advance();
            uint8_t dst = get_var(name);
            Val rhs = expr();
            if (rhs.is_const) {
                int64_t delta = is_sub ? -rhs.imm : rhs.imm;
                if (delta >= -128 && delta <= 127) {
                    if (is_hw_slot(dst)) emit(OP_ADD_RI8, slot_to_hw(dst), static_cast<uint8_t>(static_cast<int8_t>(delta)));
                    else emit(OP_ADD_MEM_I8, dst, static_cast<uint8_t>(static_cast<int8_t>(delta)));
                    return;
                }
                if (delta >= INT32_MIN && delta <= INT32_MAX) {
                    uint8_t dh = as_hw(Val{dst, false, 0}, 0);
                    emit(OP_ADD_RI32, dh, static_cast<uint32_t>(static_cast<int32_t>(delta)));
                    commit_dst(dst, dh);
                    return;
                }
            }
            uint8_t dh = as_hw(Val{dst, false, 0}, 0);
            uint8_t rh = as_hw(rhs, 1);
            emit(is_sub ? OP_SUB_RR : OP_ADD_RR, dh, rh);
            commit_dst(dst, dh);
            return;
        }

        if (t == Tok::Ident && peek(1).type == Tok::LParen) {
            expr();
            return;
        }

        advance();
    }

    void patch_jump_target(uint32_t line_idx, uint32_t target_line) {
        uint8_t op = lines()[line_idx].opcodes[0];
        if (op == OP_JMP) lines()[line_idx].operands[0] = target_line;
        else if (op == OP_TEST_JZ || op == OP_TEST_JNZ) lines()[line_idx].operands[1] = target_line;
        else if (op == OP_MOD_Z_JMP || op == OP_MOD_NZ_JMP) lines()[line_idx].operands[4] = target_line;
        else lines()[line_idx].operands[2] = target_line;
    }
    uint32_t compile_cond_jump(bool jump_if_true, uint32_t target_line) {
        Val lhs = additive();
        Tok op = peek().type;
        if ((op == Tok::Eq || op == Tok::Ne || op == Tok::Lt ||
             op == Tok::Le || op == Tok::Gt || op == Tok::Ge) &&
            peek(1).type != Tok::And && peek(1).type != Tok::Or) {
            advance();
            Val rhs = additive();
            if (peek().type != Tok::And && peek().type != Tok::Or) {
                if (rhs.is_const && rhs.imm == 0 && (op == Tok::Eq || op == Tok::Ne)) {
                    bool test_nz = (op == Tok::Eq) ? !jump_if_true : jump_if_true;
                    if (!lhs.is_const && is_hw_slot(lhs.slot) && !lines().empty()) {
                        auto& prev = lines().back();
                        if (prev.opcodes[0] == OP_MOD_CONST_U32 && prev.operands[0] == slot_to_hw(lhs.slot)) {
                            uint64_t r_a = prev.operands[1];
                            uint32_t C = static_cast<uint32_t>(prev.operands[2]);
                            if ((C & 1u) == 1u && C >= 3u) {
                                uint32_t inv = C;
                                for (int k = 0; k < 4; ++k) inv *= 2u - C * inv;
                                uint32_t max_q = 0xFFFFFFFFu / C;
                                prev.opcodes[0] = test_nz ? OP_MOD_NZ_JMP : OP_MOD_Z_JMP;
                                prev.operands[0] = r_a;
                                prev.operands[1] = C;
                                prev.operands[2] = inv;
                                prev.operands[3] = max_q;
                                prev.operands[4] = target_line;
                                return static_cast<uint32_t>(lines().size() - 1);
                            }
                        } else if (prev.opcodes[0] == OP_MOD_POW2_U32 && prev.operands[0] == slot_to_hw(lhs.slot)) {
                            uint64_t r_a = prev.operands[1];
                            uint64_t mask = prev.operands[2];
                            prev.opcodes[0] = test_nz ? OP_TEST_MASK_JNZ : OP_TEST_MASK_JZ;
                            prev.operands[0] = r_a;
                            prev.operands[1] = mask;
                            prev.operands[2] = target_line;
                            return static_cast<uint32_t>(lines().size() - 1);
                        }
                    }
                    uint8_t lh = as_hw(lhs, 0);
                    return emit(test_nz ? OP_TEST_JNZ : OP_TEST_JZ, lh, target_line);
                }
                if (rhs.is_const && rhs.imm >= INT32_MIN && rhs.imm <= INT32_MAX) {
                    uint8_t lh = as_hw(lhs, 0);
                    uint8_t jop;
                    if (jump_if_true) {
                        jop = (op == Tok::Eq) ? OP_CMP_RI_JE  : (op == Tok::Ne) ? OP_CMP_RI_JNE :
                              (op == Tok::Lt) ? OP_CMP_RI_JL  : (op == Tok::Le) ? OP_CMP_RI_JLE :
                              (op == Tok::Gt) ? OP_CMP_RI_JG  : OP_CMP_RI_JGE;
                    } else {
                        jop = (op == Tok::Eq) ? OP_CMP_RI_JNE : (op == Tok::Ne) ? OP_CMP_RI_JE  :
                              (op == Tok::Lt) ? OP_CMP_RI_JGE : (op == Tok::Le) ? OP_CMP_RI_JG  :
                              (op == Tok::Gt) ? OP_CMP_RI_JLE : OP_CMP_RI_JL;
                    }
                    return emit(jop, lh, static_cast<uint32_t>(static_cast<int32_t>(rhs.imm)), target_line);
                }
                uint8_t lh = as_hw(lhs, 0);
                uint8_t rh = as_hw(rhs, 1);
                uint8_t jop;
                if (jump_if_true) {
                    jop = (op == Tok::Eq) ? OP_CMP_JE  : (op == Tok::Ne) ? OP_CMP_JNE :
                          (op == Tok::Lt) ? OP_CMP_JL  : (op == Tok::Le) ? OP_CMP_JLE :
                          (op == Tok::Gt) ? OP_CMP_JG  : OP_CMP_JGE;
                } else {
                    jop = (op == Tok::Eq) ? OP_CMP_JNE : (op == Tok::Ne) ? OP_CMP_JE  :
                          (op == Tok::Lt) ? OP_CMP_JGE : (op == Tok::Le) ? OP_CMP_JG  :
                          (op == Tok::Gt) ? OP_CMP_JLE : OP_CMP_JL;
                }
                return emit(jop, lh, rh, target_line);
            }
            uint8_t tmp = alloc_temp();
            uint8_t dh = dst_hw(tmp, 0);
            uint8_t lh = as_hw(lhs, 0);
            uint8_t rh = as_hw(rhs, 1);
            if (!rhs.is_const && dh == rh) dh = 0;
            uint8_t sop = (op == Tok::Eq) ? OP_SET_EQ : (op == Tok::Ne) ? OP_SET_NE :
                          (op == Tok::Lt) ? OP_SET_LT : (op == Tok::Le) ? OP_SET_LE :
                          (op == Tok::Gt) ? OP_SET_GT : OP_SET_GE;
            emit(sop, dh, lh, rh);
            if (is_hw_slot(tmp) && dh != slot_to_hw(tmp)) emit(OP_MOV_RR, slot_to_hw(tmp), dh);
            else commit_dst(tmp, dh);
            lhs = Val{tmp, false, 0};
        }

        while (peek().type == Tok::And || peek().type == Tok::Or) {
            bool is_and = (advance().type == Tok::And);
            uint8_t tmp = alloc_temp();
            store_val_to_slot(tmp, lhs);
            uint8_t th = as_hw(Val{tmp, false, 0}, 0);
            uint32_t short_jmp = emit(is_and ? OP_TEST_JZ : OP_TEST_JNZ, th, 0);
            Val rhs = comparison();
            store_val_to_slot(tmp, rhs);
            patch_jump_target(short_jmp, static_cast<uint32_t>(lines().size()));
            lhs = Val{tmp, false, 0};
        }

        uint8_t ch = as_hw(lhs, 0);
        return emit(jump_if_true ? OP_TEST_JNZ : OP_TEST_JZ, ch, target_line);
    }

    Val expr(int target_slot = -1) { return logic_or(target_slot); }

    Val logic_or(int target_slot = -1) {
        Val lhs = logic_and(target_slot);
        while (match(Tok::Or)) {
            uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
            store_val_to_slot(dst, lhs);
            uint8_t dh = as_hw(Val{dst, false, 0}, 0);
            uint32_t jt = emit(OP_TEST_JNZ, dh, 0);
            Val rhs = logic_and(dst);
            store_val_to_slot(dst, rhs);
            patch_jump_target(jt, static_cast<uint32_t>(lines().size()));
            lhs = Val{dst, false, 0};
        }
        return lhs;
    }

    Val logic_and(int target_slot = -1) {
        Val lhs = logic_not(target_slot);
        while (match(Tok::And)) {
            uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
            store_val_to_slot(dst, lhs);
            uint8_t dh = as_hw(Val{dst, false, 0}, 0);
            uint32_t jf = emit(OP_TEST_JZ, dh, 0);
            Val rhs = logic_not(dst);
            store_val_to_slot(dst, rhs);
            patch_jump_target(jf, static_cast<uint32_t>(lines().size()));
            lhs = Val{dst, false, 0};
        }
        return lhs;
    }

    Val logic_not(int target_slot = -1) {
        if (match(Tok::Not)) {
            Val inner = logic_not(-1);
            if (inner.is_const) return Val{0, true, inner.imm == 0 ? 1 : 0};
            uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
            uint8_t ih = as_hw(inner, 1);
            uint8_t dh = dst_hw(dst, 0);
            emit(OP_NOT_R, dh, ih);
            commit_dst(dst, dh);
            return Val{dst, false, 0};
        }
        return comparison(target_slot);
    }

    Val comparison(int target_slot = -1) {
        Val lhs = additive(target_slot);
        Tok op = peek().type;
        if (op == Tok::Eq || op == Tok::Ne || op == Tok::Lt ||
            op == Tok::Le || op == Tok::Gt || op == Tok::Ge) {
            advance();
            Val rhs = additive(-1);
            if (lhs.is_const && rhs.is_const) {
                bool r = (op == Tok::Eq) ? (lhs.imm == rhs.imm) : (op == Tok::Ne) ? (lhs.imm != rhs.imm) :
                         (op == Tok::Lt) ? (lhs.imm < rhs.imm)  : (op == Tok::Le) ? (lhs.imm <= rhs.imm) :
                         (op == Tok::Gt) ? (lhs.imm > rhs.imm)  : (lhs.imm >= rhs.imm);
                return Val{0, true, r ? 1 : 0};
            }
            uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
            uint8_t lh = as_hw(lhs, 1);
            uint8_t rh = as_hw(rhs, 2);
            uint8_t dh = dst_hw(dst, 0);
            uint8_t sop = (op == Tok::Eq) ? OP_SET_EQ : (op == Tok::Ne) ? OP_SET_NE :
                          (op == Tok::Lt) ? OP_SET_LT : (op == Tok::Le) ? OP_SET_LE :
                          (op == Tok::Gt) ? OP_SET_GT : OP_SET_GE;
            emit(sop, dh, lh, rh);
            commit_dst(dst, dh);
            return Val{dst, false, 0};
        }
        return lhs;
    }

    Val additive(int target_slot = -1) {
        bool has_op = (peek(1).type == Tok::Plus || peek(1).type == Tok::Minus);
        Val lhs = multiplicative(has_op ? -1 : target_slot);
        while (peek().type == Tok::Plus || peek().type == Tok::Minus) {
            Tok op = advance().type;
            Val rhs = multiplicative(-1);
            bool more = (peek().type == Tok::Plus || peek().type == Tok::Minus);
            if (lhs.is_const && rhs.is_const) {
                lhs = Val{0, true, op == Tok::Plus ? (lhs.imm + rhs.imm) : (lhs.imm - rhs.imm)};
                continue;
            }
            uint8_t dst = (!more && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
            if (rhs.is_const && rhs.imm >= -128 && rhs.imm <= 127) {
                int8_t d = static_cast<int8_t>(op == Tok::Plus ? rhs.imm : -rhs.imm);
                uint8_t lh = as_hw(lhs, 0);
                uint8_t dh = dst_hw(dst, 0);
                if (dh != lh) emit(OP_MOV_RR, dh, lh);
                emit(OP_ADD_RI8, dh, static_cast<uint8_t>(d));
                commit_dst(dst, dh);
            } else {
                uint8_t lh = as_hw(lhs, 0);
                uint8_t rh = as_hw(rhs, 1);
                uint8_t dh = dst_hw(dst, 0);
                bool aliased = (!rhs.is_const && dh == rh);
                uint8_t work_hw = aliased ? 0 : dh;
                if (work_hw != lh) emit(OP_MOV_RR, work_hw, lh);
                emit(op == Tok::Plus ? OP_ADD_RR : OP_SUB_RR, work_hw, rh);
                if (aliased && is_hw_slot(dst)) emit(OP_MOV_RR, dh, work_hw);
                else commit_dst(dst, work_hw);
            }
            lhs = Val{dst, false, 0};
        }
        return lhs;
    }
    Val multiplicative(int target_slot = -1) {
        bool has_op = (peek(1).type == Tok::Star || peek(1).type == Tok::Slash || peek(1).type == Tok::Percent);
        Val lhs = unary(has_op ? -1 : target_slot);
        while (peek().type == Tok::Star || peek().type == Tok::Slash || peek().type == Tok::Percent) {
            Tok op = advance().type;
            Val rhs = unary(-1);
            bool more = (peek().type == Tok::Star || peek().type == Tok::Slash || peek().type == Tok::Percent);
            if (lhs.is_const && rhs.is_const && (op == Tok::Star || rhs.imm != 0)) {
                lhs = Val{0, true, op == Tok::Star ? (lhs.imm * rhs.imm) : (op == Tok::Slash ? lhs.imm / rhs.imm : lhs.imm % rhs.imm)};
                continue;
            }
            if (rhs.is_const && rhs.imm == 1 && (op == Tok::Slash || op == Tok::Percent)) {
                if (op == Tok::Percent) lhs = Val{0, true, 0};
                continue;
            }

            uint8_t dst = (!more && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
            if (op == Tok::Star) {
                if (rhs.is_const && rhs.imm >= INT32_MIN && rhs.imm <= INT32_MAX) {
                    uint8_t lh = as_hw(lhs, 0);
                    uint8_t dh = dst_hw(dst, 0);
                    emit(OP_MUL_RI32, dh, lh, static_cast<uint32_t>(static_cast<int32_t>(rhs.imm)));
                    commit_dst(dst, dh);
                } else {
                    uint8_t lh = as_hw(lhs, 0);
                    uint8_t rh = as_hw(rhs, 1);
                    uint8_t dh = dst_hw(dst, 0);
                    bool aliased = (!rhs.is_const && dh == rh);
                    uint8_t work_hw = aliased ? 0 : dh;
                    if (work_hw != lh) emit(OP_MOV_RR, work_hw, lh);
                    emit(OP_MUL_RR, work_hw, rh);
                    if (aliased && is_hw_slot(dst)) emit(OP_MOV_RR, dh, work_hw);
                    else commit_dst(dst, work_hw);
                }
            } else if (op == Tok::Percent && rhs.is_const && rhs.imm >= 2 && rhs.imm < (1LL << 30) &&
                       (static_cast<uint32_t>(rhs.imm) & (static_cast<uint32_t>(rhs.imm) - 1)) == 0) {
                uint32_t C = static_cast<uint32_t>(rhs.imm);
                uint8_t lh = as_hw(lhs, 1);
                uint8_t dh = dst_hw(dst, 1);
                emit(OP_MOD_POW2_U32, dh, lh, C - 1u, C);
                commit_dst(dst, dh);
            } else if (rhs.is_const && rhs.imm >= 3 && rhs.imm < (1LL << 30) &&
                       (static_cast<uint32_t>(rhs.imm) & (static_cast<uint32_t>(rhs.imm) - 1)) != 0) {
                uint32_t C = static_cast<uint32_t>(rhs.imm);
                uint32_t s = static_cast<uint32_t>(std::bit_width(C) - 1);
                uint32_t k = 32u + s;
                uint32_t M32 = static_cast<uint32_t>(((1ULL << k) + C - 1ULL) / C);
                uint8_t lh = as_hw(lhs, 1);
                uint8_t dh = dst_hw(dst, 1);
                if (op == Tok::Percent && dh == lh && is_hw_slot(dst)) {
                    emit(OP_MOD_CONST_INPLACE, lh, C, M32, k);
                } else {
                    emit(op == Tok::Slash ? OP_DIV_CONST_U32 : OP_MOD_CONST_U32, dh, lh, C, M32, k);
                    commit_dst(dst, dh);
                }
            } else {
                uint8_t lh = as_hw(lhs, 0);
                uint8_t rh = as_hw(rhs, 1);
                uint8_t dh = dst_hw(dst, 1);
                emit(op == Tok::Slash ? OP_DIV_RR : OP_MOD_RR, dh, lh, rh);
                commit_dst(dst, dh);
            }
            lhs = Val{dst, false, 0};
        }
        return lhs;
    }

    Val unary(int target_slot = -1) {
        if (match(Tok::Minus)) {
            Val inner = unary(-1);
            if (inner.is_const) return Val{0, true, -inner.imm};
            uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
            uint8_t ih = as_hw(inner, 1);
            uint8_t dh = dst_hw(dst, 0);
            emit(OP_NEG_R, dh, ih);
            commit_dst(dst, dh);
            return Val{dst, false, 0};
        }
        return primary(target_slot);
    }

    Val primary(int target_slot = -1) {
        if (match(Tok::True))  return Val{0, true, 1};
        if (match(Tok::False)) return Val{0, true, 0};
        if (peek().type == Tok::IntLit) return Val{0, true, advance().val};

        if (match(Tok::IntCast)) {
            match(Tok::LParen);
            if (match(Tok::Input)) {
                match(Tok::LParen);
                if (peek().type == Tok::StrLit) {
                    const char* sp = intern_str(advance().text);
                    emit(OP_PRINT_STR, reinterpret_cast<uint64_t>(sp), reinterpret_cast<uint64_t>(&gsl_bridge_print_str));
                }
                match(Tok::RParen);
                match(Tok::RParen);
                uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                uint8_t dh = dst_hw(dst, 0);
                emit(OP_INPUT_I64, reinterpret_cast<uint64_t>(&gsl_bridge_input), dh);
                commit_dst(dst, dh);
                return Val{dst, false, 0};
            }
            Val inner = expr(target_slot);
            match(Tok::RParen);
            return inner;
        }

        if (match(Tok::Input)) {
            match(Tok::LParen);
            if (peek().type == Tok::StrLit) {
                const char* sp = intern_str(advance().text);
                emit(OP_PRINT_STR, reinterpret_cast<uint64_t>(sp), reinterpret_cast<uint64_t>(&gsl_bridge_print_str));
            }
            match(Tok::RParen);
            uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
            uint8_t dh = dst_hw(dst, 0);
            emit(OP_INPUT_I64, reinterpret_cast<uint64_t>(&gsl_bridge_input), dh);
            commit_dst(dst, dh);
            return Val{dst, false, 0};
        }

        if (peek().type == Tok::Ident) {
            std::string name = advance().text;
            if (match(Tok::LParen)) {
                std::vector<Val> args;
                while (peek().type != Tok::RParen && peek().type != Tok::Eof) {
                    args.push_back(expr());
                    match(Tok::Comma);
                }
                match(Tok::RParen);

                static constexpr uint64_t FRAME_ADV = 192;
                for (size_t i = 0; i < args.size(); ++i) {
                    uint8_t ah = as_hw(args[i], 0);
                    emit(OP_STORE_MEM, FRAME_ADV + i, ah);
                }
                uint8_t dst = (target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
                auto it = func_ids.find(name);
                if (it != func_ids.end() && engine_ptr) {
                    uint8_t dh = dst_hw(dst, 0);
                    uint64_t fn_slot_addr = reinterpret_cast<uint64_t>(&engine_ptr->fn_table[it->second]);
                    emit(OP_CALL, FRAME_ADV, fn_slot_addr, dh);
                    commit_dst(dst, dh);
                }
                return Val{dst, false, 0};
            }
            return Val{get_var(name), false, 0};
        }

        if (match(Tok::LParen)) {
            Val r = expr(target_slot);
            match(Tok::RParen);
            return r;
        }
        advance();
        return Val{0, true, 0};
    }
};

} // namespace Geemeth