#pragma once
#include <bit>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace Geemeth {

enum class Tok : uint8_t {
    Eof = 0, Newline, Indent, Dedent,
    Ident, IntLit, FloatLit, StrLit,
    Def, Class, Return, Pass, While, For, PFor, In, Range, If, Elif, Else, Break, Continue,
    Import, From, As, Super,
    True, False, None, And, Or, Not, Is,
    Print, Input, IntCast, FloatCast, StrCast, Len,
    Assign, PlusAssign, MinusAssign,
    Plus, Minus, Star, Pow, Slash, FloorDiv, Percent,
    Eq, Ne, Lt, Le, Gt, Ge,
    Arrow, Colon, Comma, Dot, LParen, RParen, LBracket, RBracket, LBrace, RBrace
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

    std::string read_string_body(char q) {
        std::string s;
        while (peek() != q && peek() != '\0' && peek() != '\n') {
            char ch = advance();
            if (ch == '\\' && peek() != '\0') {
                char esc = advance();
                if (esc == 'n') s.push_back('\n');
                else if (esc == 't') s.push_back('\t');
                else if (esc == 'r') s.push_back('\r');
                else s.push_back(esc);
            } else {
                s.push_back(ch);
            }
        }
        if (peek() == q) advance();
        return s;
    }

    void lex_fstring(char q, std::vector<Token>& toks) {
        std::string raw = read_string_body(q);
        toks.push_back({Tok::LParen, "(", 0});
        bool any = false;
        size_t i = 0;
        std::string lit;
        auto flush_lit = [&]() {
            if (!lit.empty() || !any) {
                if (any) toks.push_back({Tok::Plus, "+", 0});
                toks.push_back({Tok::StrLit, lit, 0});
                lit.clear();
                any = true;
            }
        };
        while (i < raw.size()) {
            if (raw[i] == '{') {
                if (i + 1 < raw.size() && raw[i + 1] == '{') { lit.push_back('{'); i += 2; continue; }
                if (!lit.empty()) flush_lit();
                size_t j = i + 1;
                int bd = 1;
                while (j < raw.size() && bd > 0) {
                    if (raw[j] == '{') ++bd;
                    else if (raw[j] == '}') --bd;
                    ++j;
                }
                std::string expr_src = raw.substr(i + 1, (bd == 0 ? j - 1 : j) - (i + 1));
                if (any) toks.push_back({Tok::Plus, "+", 0});
                toks.push_back({Tok::StrCast, "str", 0});
                toks.push_back({Tok::LParen, "(", 0});
                Lexer sub(expr_src);
                auto sub_toks = sub.tokenize();
                for (const auto& st : sub_toks) {
                    if (st.type != Tok::Eof && st.type != Tok::Newline && st.type != Tok::Indent && st.type != Tok::Dedent) {
                        toks.push_back(st);
                    }
                }
                toks.push_back({Tok::RParen, ")", 0});
                any = true;
                i = j;
            } else if (raw[i] == '}' && i + 1 < raw.size() && raw[i + 1] == '}') {
                lit.push_back('}');
                i += 2;
            } else {
                lit.push_back(raw[i++]);
            }
        }
        if (!lit.empty() || !any) flush_lit();
        toks.push_back({Tok::RParen, ")", 0});
    }

public:
    explicit Lexer(std::string source) : src(std::move(source)) {}

    std::vector<Token> tokenize() {
        std::vector<Token> toks;
        std::vector<int> indent_stack{0};
        bool at_line_start = true;
        int bracket_depth = 0;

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

                if (bracket_depth == 0) {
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
            }

            while (peek() == ' ' || peek() == '\t' || peek() == '\r') advance();
            char c = advance();
            if (c == '\0') break;
            if (c == '\n') {
                at_line_start = true;
                if (bracket_depth == 0) toks.push_back({Tok::Newline, "\n", 0});
                continue;
            }
            if (c == '#') { while (peek() != '\n' && peek() != '\0') advance(); continue; }

            if ((c == 'f' || c == 'F') && (peek() == '"' || peek() == '\'')) {
                lex_fstring(advance(), toks);
                continue;
            }
            if (c == '"' || c == '\'') {
                toks.push_back({Tok::StrLit, read_string_body(c), 0});
                continue;
            }

            if (c == '+') { toks.push_back(match('=') ? Token{Tok::PlusAssign, "+=", 0} : Token{Tok::Plus, "+", 0}); continue; }
            if (c == '-') { toks.push_back(match('>') ? Token{Tok::Arrow, "->", 0} : match('=') ? Token{Tok::MinusAssign, "-=", 0} : Token{Tok::Minus, "-", 0}); continue; }
            if (c == '*') { toks.push_back(match('*') ? Token{Tok::Pow, "**", 0} : Token{Tok::Star, "*", 0}); continue; }
            if (c == '/') { toks.push_back(match('/') ? Token{Tok::FloorDiv, "//", 0} : Token{Tok::Slash, "/", 0}); continue; }
            if (c == '%') { toks.push_back({Tok::Percent, "%", 0}); continue; }
            if (c == ':') { toks.push_back({Tok::Colon, ":", 0}); continue; }
            if (c == ',') { toks.push_back({Tok::Comma, ",", 0}); continue; }
            if (c == '.') { toks.push_back({Tok::Dot, ".", 0}); continue; }
            if (c == '(') { ++bracket_depth; toks.push_back({Tok::LParen, "(", 0}); continue; }
            if (c == ')') { if (bracket_depth > 0) --bracket_depth; toks.push_back({Tok::RParen, ")", 0}); continue; }
            if (c == '[') { ++bracket_depth; toks.push_back({Tok::LBracket, "[", 0}); continue; }
            if (c == ']') { if (bracket_depth > 0) --bracket_depth; toks.push_back({Tok::RBracket, "]", 0}); continue; }
            if (c == '{') { ++bracket_depth; toks.push_back({Tok::LBrace, "{", 0}); continue; }
            if (c == '}') { if (bracket_depth > 0) --bracket_depth; toks.push_back({Tok::RBrace, "}", 0}); continue; }
            if (c == '=') { toks.push_back(match('=') ? Token{Tok::Eq, "==", 0} : Token{Tok::Assign, "=", 0}); continue; }
            if (c == '!') { if (match('=')) toks.push_back({Tok::Ne, "!=", 0}); continue; }
            if (c == '<') { toks.push_back(match('=') ? Token{Tok::Le, "<=", 0} : Token{Tok::Lt, "<", 0}); continue; }
            if (c == '>') { toks.push_back(match('=') ? Token{Tok::Ge, ">=", 0} : Token{Tok::Gt, ">", 0}); continue; }

            if (std::isdigit(static_cast<unsigned char>(c))) {
                size_t start = pos - 1;
                int64_t v = c - '0';
                while (std::isdigit(static_cast<unsigned char>(peek()))) v = v * 10 + (advance() - '0');
                bool is_float = false;
                if (peek() == '.' && std::isdigit(static_cast<unsigned char>(peek(1)))) {
                    is_float = true;
                    advance();
                    while (std::isdigit(static_cast<unsigned char>(peek()))) advance();
                }
                if (peek() == 'e' || peek() == 'E') {
                    is_float = true;
                    advance();
                    if (peek() == '+' || peek() == '-') advance();
                    while (std::isdigit(static_cast<unsigned char>(peek()))) advance();
                }
                if (is_float) {
                    std::string fstr = src.substr(start, pos - start);
                    double d = std::strtod(fstr.c_str(), nullptr);
                    toks.push_back({Tok::FloatLit, "", std::bit_cast<int64_t>(d)});
                } else {
                    toks.push_back({Tok::IntLit, "", v});
                }
                continue;
            }

            if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
                size_t start = pos - 1;
                while (std::isalnum(static_cast<unsigned char>(peek())) || peek() == '_') advance();
                std::string s = src.substr(start, pos - start);
                if (s == "def")           toks.push_back({Tok::Def, s, 0});
                else if (s == "class")    toks.push_back({Tok::Class, s, 0});
                else if (s == "return")   toks.push_back({Tok::Return, s, 0});
                else if (s == "pass")     toks.push_back({Tok::Pass, s, 0});
                else if (s == "while")    toks.push_back({Tok::While, s, 0});
                else if (s == "for")      toks.push_back({Tok::For, s, 0});
                else if (s == "pfor")     toks.push_back({Tok::PFor, s, 0});
                else if (s == "in")       toks.push_back({Tok::In, s, 0});
                else if (s == "range")    toks.push_back({Tok::Range, s, 0});
                else if (s == "if")       toks.push_back({Tok::If, s, 0});
                else if (s == "elif")     toks.push_back({Tok::Elif, s, 0});
                else if (s == "else")     toks.push_back({Tok::Else, s, 0});
                else if (s == "break")    toks.push_back({Tok::Break, s, 0});
                else if (s == "continue") toks.push_back({Tok::Continue, s, 0});
                else if (s == "import")   toks.push_back({Tok::Import, s, 0});
                else if (s == "from")     toks.push_back({Tok::From, s, 0});
                else if (s == "as")       toks.push_back({Tok::As, s, 0});
                else if (s == "super")    toks.push_back({Tok::Super, s, 0});
                else if (s == "True")     toks.push_back({Tok::True, s, 1});
                else if (s == "False")    toks.push_back({Tok::False, s, 0});
                else if (s == "None")     toks.push_back({Tok::None, s, 0});
                else if (s == "and")      toks.push_back({Tok::And, s, 0});
                else if (s == "or")       toks.push_back({Tok::Or, s, 0});
                else if (s == "not")      toks.push_back({Tok::Not, s, 0});
                else if (s == "is")       toks.push_back({Tok::Is, s, 0});
                else if (s == "print")    toks.push_back({Tok::Print, s, 0});
                else if (s == "input")    toks.push_back({Tok::Input, s, 0});
                else if (s == "int")      toks.push_back({Tok::IntCast, s, 0});
                else if (s == "float")    toks.push_back({Tok::FloatCast, s, 0});
                else if (s == "str")      toks.push_back({Tok::StrCast, s, 0});
                else if (s == "len")      toks.push_back({Tok::Len, s, 0});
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

} // namespace Geemeth