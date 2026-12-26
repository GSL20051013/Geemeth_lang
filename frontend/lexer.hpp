#pragma once
#include "../core/mem.hpp"
#include <cctype>

namespace Geemeth {

enum class Tok : uint8_t {
    Eof = 0, Newline, Indent, Dedent,
    Ident, IntLit, FloatLit, StrLit,
    Def, Class, Return, Pass, While, For, PFor, In, Range, If, Elif, Else, Break, Continue,
    Import, From, As, Super, True, False, None, And, Or, Not, Is,
    Try, Except, Finally, Raise, With, Lambda, Global, Nonlocal, Assert, Del,
    Print, Input, IntCast, FloatCast, StrCast, Len,
    Assign, PlusAssign, MinusAssign, MulAssign, DivAssign, FloorDivAssign, ModAssign, PowAssign,
    AndAssign, OrAssign, XorAssign, ShlAssign, ShrAssign,
    Plus, Minus, Star, Pow, Slash, FloorDiv, Percent,
    BitAnd, BitOr, BitXor, BitNot, Shl, Shr,
    Eq, Ne, Lt, Le, Gt, Ge,
    Arrow, Colon, Comma, Dot, At, Semi, LParen, RParen, LBracket, RBracket, LBrace, RBrace
};

struct Token { Tok type{Tok::Eof}; std::string_view text; int64_t val{0}; };

class Lexer {
    std::string_view src;
    BumpSlabArena&   arena;
    size_t           pos{0};

    GSL_INLINE char peek(size_t off = 0) const noexcept { return (pos + off < src.size()) ? src[pos + off] : '\0'; }
    GSL_INLINE char advance() noexcept { return pos < src.size() ? src[pos++] : '\0'; }
    GSL_INLINE bool match(char c) noexcept { if (peek() == c) { advance(); return true; } return false; }

    std::string_view read_string_body(char q, bool triple) {
        size_t raw_start = pos; bool has_esc = false;
        while (pos < src.size()) {
            char ch = peek();
            if (triple) {
                if (ch == q && peek(1) == q && peek(2) == q) {
                    std::string_view raw = src.substr(raw_start, pos - raw_start); pos += 3;
                    if (!has_esc) return raw; break;
                }
            } else if (ch == q || ch == '\n') {
                std::string_view raw = src.substr(raw_start, pos - raw_start);
                if (ch == q) advance();
                if (!has_esc) return raw; break;
            }
            if (ch == '\\') { has_esc = true; advance(); if (pos < src.size()) advance(); }
            else advance();
        }
        if (!has_esc) return src.substr(raw_start, pos - raw_start);
        size_t end_p = pos, scan = raw_start;
        size_t lim = triple ? (end_p >= 3 && src[end_p-1]==q && src[end_p-2]==q && src[end_p-3]==q ? end_p - 3 : end_p)
                            : (end_p > raw_start && src[end_p-1]==q ? end_p - 1 : end_p);
        std::string tmp; tmp.reserve(lim - raw_start);
        while (scan < lim) {
            char c = src[scan++];
            if (c == '\\' && scan < lim) {
                char e = src[scan++];
                tmp.push_back(e=='n' ? '\n' : e=='t' ? '\t' : e=='r' ? '\r' : e=='0' ? '\0' : e);
            } else tmp.push_back(c);
        }
        return arena.copy_sv(tmp);
    }

    void lex_fstring(char q, bool triple, std::vector<Token>& toks) {
        std::string_view raw = read_string_body(q, triple);
        toks.push_back({Tok::LParen, "(", 0});
        bool any = false; size_t i = 0; std::string lit;
        auto flush = [&]() {
            if (!lit.empty() || !any) {
                if (any) toks.push_back({Tok::Plus, "+", 0});
                toks.push_back({Tok::StrLit, arena.copy_sv(lit), 0});
                lit.clear(); any = true;
            }
        };
        while (i < raw.size()) {
            if (raw[i] == '{') {
                if (i + 1 < raw.size() && raw[i + 1] == '{') { lit.push_back('{'); i += 2; continue; }
                if (!lit.empty()) flush();
                size_t j = i + 1; int bd = 1; char in_q = 0;
                while (j < raw.size() && bd > 0) {
                    char rc = raw[j];
                    if (in_q) { if (rc == '\\' && j + 1 < raw.size()) { j += 2; continue; } if (rc == in_q) in_q = 0; }
                    else { if (rc == '\'' || rc == '"') in_q = rc; else if (rc == '{') ++bd; else if (rc == '}') --bd; }
                    ++j;
                }
                std::string_view esrc = arena.copy_sv(raw.substr(i + 1, (bd == 0 ? j - 1 : j) - (i + 1)));
                if (any) toks.push_back({Tok::Plus, "+", 0});
                toks.push_back({Tok::StrCast, "str", 0}); toks.push_back({Tok::LParen, "(", 0});
                for (const auto& st : Lexer(esrc, arena).tokenize()) {
                    if (st.type != Tok::Eof && st.type != Tok::Newline && st.type != Tok::Indent && st.type != Tok::Dedent) toks.push_back(st);
                }
                toks.push_back({Tok::RParen, ")", 0});
                any = true; i = j;
            } else if (raw[i] == '}' && i + 1 < raw.size() && raw[i + 1] == '}') { lit.push_back('}'); i += 2; }
            else lit.push_back(raw[i++]);
        }
        if (!lit.empty() || !any) flush();
        toks.push_back({Tok::RParen, ")", 0});
    }

public:
    Lexer(std::string_view source, BumpSlabArena& ar) : src(source), arena(ar) {}

    std::vector<Token> tokenize() {
        std::vector<Token> toks; toks.reserve(src.size() / 4 + 16);
        std::vector<int> istack{0}; bool at_start = true; int bdepth = 0;
        while (pos < src.size()) {
            if (at_start) {
                int sp = 0; while (peek() == ' ' || peek() == '\t') sp += (advance() == '\t') ? 4 : 1;
                if (peek() == '#') while (peek() != '\n' && peek() != '\0') advance();
                if (peek() == '\r' || peek() == '\n') { if (peek() == '\r') advance(); if (peek() == '\n') advance(); continue; }
                at_start = false; if (peek() == '\0') break;
                if (bdepth == 0) {
                    if (sp > istack.back()) { istack.push_back(sp); toks.push_back({Tok::Indent, "", 0}); }
                    else while (istack.size() > 1 && istack.back() > sp) { istack.pop_back(); toks.push_back({Tok::Dedent, "", 0}); }
                }
            }
            while (peek() == ' ' || peek() == '\t' || peek() == '\r') advance();
            char c = advance(); if (!c) break;
            if (c == '\\' && (peek() == '\n' || peek() == '\r')) { if (peek() == '\r') advance(); if (peek() == '\n') advance(); continue; }
            if (c == '\n') { at_start = true; if (!bdepth) toks.push_back({Tok::Newline, "\n", 0}); continue; }
            if (c == '#') { while (peek() != '\n' && peek() != '\0') advance(); continue; }
            if ((c == 'f' || c == 'F' || c == 'r' || c == 'R' || c == 'b' || c == 'B') && (peek() == '"' || peek() == '\'')) {
                bool is_f = (c == 'f' || c == 'F');
                char q = advance(); bool tri = (peek() == q && peek(1) == q); if (tri) { advance(); advance(); }
                if (is_f) lex_fstring(q, tri, toks);
                else toks.push_back({Tok::StrLit, read_string_body(q, tri), 0});
                continue;
            }
            if (c == '"' || c == '\'') {
                bool tri = (peek() == c && peek(1) == c); if (tri) { advance(); advance(); }
                toks.push_back({Tok::StrLit, read_string_body(c, tri), 0}); continue;
            }
            switch (c) {
            case '+': toks.push_back(match('=') ? Token{Tok::PlusAssign,"+=",0} : Token{Tok::Plus,"+",0}); continue;
            case '-': toks.push_back(match('>') ? Token{Tok::Arrow,"->",0} : match('=') ? Token{Tok::MinusAssign,"-=",0} : Token{Tok::Minus,"-",0}); continue;
            case '*': toks.push_back(match('*') ? (match('=') ? Token{Tok::PowAssign,"**=",0} : Token{Tok::Pow,"**",0}) : (match('=') ? Token{Tok::MulAssign,"*=",0} : Token{Tok::Star,"*",0})); continue;
            case '/': toks.push_back(match('/') ? (match('=') ? Token{Tok::FloorDivAssign,"//=",0} : Token{Tok::FloorDiv,"//",0}) : (match('=') ? Token{Tok::DivAssign,"/=",0} : Token{Tok::Slash,"/",0})); continue;
            case '%': toks.push_back(match('=') ? Token{Tok::ModAssign,"%=",0} : Token{Tok::Percent,"%",0}); continue;
            case '&': toks.push_back(match('=') ? Token{Tok::AndAssign,"&=",0} : Token{Tok::BitAnd,"&",0}); continue;
            case '|': toks.push_back(match('=') ? Token{Tok::OrAssign,"|=",0}  : Token{Tok::BitOr,"|",0}); continue;
            case '^': toks.push_back(match('=') ? Token{Tok::XorAssign,"^=",0} : Token{Tok::BitXor,"^",0}); continue;
            case '~': toks.push_back({Tok::BitNot,"~",0}); continue;
            case ':': toks.push_back({Tok::Colon,":",0}); continue;
            case ',': toks.push_back({Tok::Comma,",",0}); continue;
            case '@': toks.push_back({Tok::At,"@",0}); continue;
            case ';': toks.push_back({Tok::Semi,";",0}); continue;
            case '(': ++bdepth; toks.push_back({Tok::LParen,"(",0}); continue;
            case ')': if (bdepth > 0) --bdepth; toks.push_back({Tok::RParen,")",0}); continue;
            case '[': ++bdepth; toks.push_back({Tok::LBracket,"[",0}); continue;
            case ']': if (bdepth > 0) --bdepth; toks.push_back({Tok::RBracket,"]",0}); continue;
            case '{': ++bdepth; toks.push_back({Tok::LBrace,"{",0}); continue;
            case '}': if (bdepth > 0) --bdepth; toks.push_back({Tok::RBrace,"}",0}); continue;
            case '=': toks.push_back(match('=') ? Token{Tok::Eq,"==",0} : Token{Tok::Assign,"=",0}); continue;
            case '!': if (match('=')) toks.push_back({Tok::Ne,"!=",0}); continue;
            case '<': toks.push_back(match('<') ? (match('=') ? Token{Tok::ShlAssign,"<<=",0} : Token{Tok::Shl,"<<",0}) : (match('=') ? Token{Tok::Le,"<=",0} : Token{Tok::Lt,"<",0})); continue;
            case '>': toks.push_back(match('>') ? (match('=') ? Token{Tok::ShrAssign,">>=",0} : Token{Tok::Shr,">>",0}) : (match('=') ? Token{Tok::Ge,">=",0} : Token{Tok::Gt,">",0})); continue;
            default: break;
            }
            if (c == '.' && peek() == '.' && peek(1) == '.') { advance(); advance(); toks.push_back({Tok::None, "...", 0}); continue; }
            if (c == '.' && std::isdigit(static_cast<unsigned char>(peek()))) {
                char buf[64]; size_t bi = 0; buf[bi++] = '.';
                while ((std::isdigit(static_cast<unsigned char>(peek())) || peek() == '_') && bi < 62) { char d = advance(); if (d != '_') buf[bi++] = d; }
                if ((peek() == 'e' || peek() == 'E') && bi < 60) {
                    buf[bi++] = advance(); if ((peek() == '+' || peek() == '-') && bi < 61) buf[bi++] = advance();
                    while ((std::isdigit(static_cast<unsigned char>(peek())) || peek() == '_') && bi < 62) { char d = advance(); if (d != '_') buf[bi++] = d; }
                }
                buf[bi] = '\0'; toks.push_back({Tok::FloatLit, "", std::bit_cast<int64_t>(std::strtod(buf, nullptr))}); continue;
            }
            if (c == '.') { toks.push_back({Tok::Dot, ".", 0}); continue; }
            if (std::isdigit(static_cast<unsigned char>(c))) {
                if (c == '0' && (peek() == 'x' || peek() == 'X')) {
                    advance(); uint64_t v = 0;
                    while (std::isxdigit(static_cast<unsigned char>(peek())) || peek() == '_') {
                        char d = advance(); if (d == '_') continue;
                        v = (v << 4) | static_cast<uint64_t>(d <= '9' ? d - '0' : (d >= 'a' ? d - 'a' + 10 : d - 'A' + 10));
                    }
                    toks.push_back({Tok::IntLit, "", static_cast<int64_t>(v)}); continue;
                }
                if (c == '0' && (peek() == 'b' || peek() == 'B')) {
                    advance(); uint64_t v = 0;
                    while (peek() == '0' || peek() == '1' || peek() == '_') { char d = advance(); if (d != '_') v = (v << 1) | (d - '0'); }
                    toks.push_back({Tok::IntLit, "", static_cast<int64_t>(v)}); continue;
                }
                if (c == '0' && (peek() == 'o' || peek() == 'O')) {
                    advance(); uint64_t v = 0;
                    while ((peek() >= '0' && peek() <= '7') || peek() == '_') { char d = advance(); if (d != '_') v = (v << 3) | (d - '0'); }
                    toks.push_back({Tok::IntLit, "", static_cast<int64_t>(v)}); continue;
                }
                char buf[64]; size_t bi = 0; buf[bi++] = c; int64_t v = c - '0';
                while (std::isdigit(static_cast<unsigned char>(peek())) || peek() == '_') {
                    char d = advance(); if (d == '_') continue; v = v * 10 + (d - '0'); if (bi < 62) buf[bi++] = d;
                }
                bool is_f = false;
                if (peek() == '.' && peek(1) != '.') {
                    is_f = true; if (bi < 62) buf[bi++] = advance();
                    while (std::isdigit(static_cast<unsigned char>(peek())) || peek() == '_') { char d = advance(); if (d != '_' && bi < 62) buf[bi++] = d; }
                }
                if (peek() == 'e' || peek() == 'E') {
                    is_f = true; if (bi < 61) buf[bi++] = advance();
                    if ((peek() == '+' || peek() == '-') && bi < 62) buf[bi++] = advance();
                    while (std::isdigit(static_cast<unsigned char>(peek())) || peek() == '_') { char d = advance(); if (d != '_' && bi < 62) buf[bi++] = d; }
                }
                if (is_f) { buf[bi] = '\0'; toks.push_back({Tok::FloatLit, "", std::bit_cast<int64_t>(std::strtod(buf, nullptr))}); }
                else toks.push_back({Tok::IntLit, "", v});
                continue;
            }
            if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
                size_t st = pos - 1; while (std::isalnum(static_cast<unsigned char>(peek())) || peek() == '_') advance();
                std::string_view s = src.substr(st, pos - st);
                Tok kw = Tok::Ident;
                if (s == "if") kw = Tok::If; else if (s == "in") kw = Tok::In; else if (s == "or") kw = Tok::Or;
                else if (s == "is") kw = Tok::Is; else if (s == "as") kw = Tok::As; else if (s == "def") kw = Tok::Def;
                else if (s == "for") kw = Tok::For; else if (s == "and") kw = Tok::And; else if (s == "not") kw = Tok::Not;
                else if (s == "try") kw = Tok::Try; else if (s == "del") kw = Tok::Del;
                else if (s == "int") kw = Tok::IntCast; else if (s == "str") kw = Tok::StrCast; else if (s == "len") kw = Tok::Len;
                else if (s == "elif") kw = Tok::Elif; else if (s == "else") kw = Tok::Else; else if (s == "pass") kw = Tok::Pass;
                else if (s == "pfor") kw = Tok::PFor; else if (s == "from") kw = Tok::From; else if (s == "None") kw = Tok::None;
                else if (s == "with") kw = Tok::With;
                else if (s == "True") { toks.push_back({Tok::True, s, 1}); continue; }
                else if (s == "while") kw = Tok::While; else if (s == "class") kw = Tok::Class; else if (s == "range") kw = Tok::Range;
                else if (s == "break") kw = Tok::Break; else if (s == "False") kw = Tok::False; else if (s == "print") kw = Tok::Print;
                else if (s == "input") kw = Tok::Input; else if (s == "float") kw = Tok::FloatCast; else if (s == "super") kw = Tok::Super;
                else if (s == "raise") kw = Tok::Raise;
                else if (s == "return") kw = Tok::Return; else if (s == "import") kw = Tok::Import;
                else if (s == "except") kw = Tok::Except; else if (s == "lambda") kw = Tok::Lambda;
                else if (s == "global") kw = Tok::Global; else if (s == "assert") kw = Tok::Assert;
                else if (s == "finally") kw = Tok::Finally; else if (s == "nonlocal") kw = Tok::Nonlocal;
                else if (s == "continue") kw = Tok::Continue;
                toks.push_back({kw, s, 0}); continue;
            }
        }
        while (istack.size() > 1) { istack.pop_back(); toks.push_back({Tok::Dedent, "", 0}); }
        toks.push_back({Tok::Eof, "", 0});
        return toks;
    }
};

} // namespace Geemeth