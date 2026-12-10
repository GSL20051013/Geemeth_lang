#include <bit>
#include <cstdint>
#include <string>
#include <string_view>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <charconv>
#include <cstddef>
#include <vector>

#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#elif defined(_WIN32)
#include <io.h>
#endif


#define OP_HALT       0
#define JMP           1
#define JMP_FALSE     2
#define JMP_TRUE      3
#define CALL          4
#define RET           5
#define RET_VOID      6
#define ALLOC_LOCALS  7

#define PUSH_VAL      8
#define POP_VAL       9
#define ASSIGN_VAR    10
#define LOAD_VAR      11
#define STORE_VAR     12
#define LOAD_LOCAL    13
#define STORE_LOCAL   14

#define ADD_I64       15
#define SUB_I64       16
#define MUL_I64       17
#define DIV_I64       18
#define MOD_I64       19
#define NEG_I64       20
#define EQ_I64        21
#define NE_I64        22
#define LT_I64        23
#define LE_I64        24
#define GT_I64        25
#define GE_I64        26

#define ADD_F64       27
#define SUB_F64       28
#define MUL_F64       29
#define DIV_F64       30
#define LT_F64        31
#define GT_F64        32

#define NOT_BOOL      33

#define PRINT_I64     34
#define PRINT_F64     35
#define PRINT_BOOL    36
#define PRINT_STR8    37
#define INPUT_I64     38
#define INPUT_STR8    39

namespace string {

struct alignas(8) shortstring {
    char text[8]{};

    constexpr shortstring() noexcept = default;

    constexpr shortstring(std::string_view sv) noexcept {
        for (std::size_t i = 0; i < sv.size() && i < 8; ++i) {
            text[i] = sv[i];
        }
    }

    constexpr uint64_t raw() const noexcept {
        return std::bit_cast<uint64_t>(*this);
    }

    constexpr bool operator==(const shortstring& other) const noexcept {
        return raw() == other.raw();
    }

    constexpr std::string_view view() const noexcept {
        std::size_t len = 0;
        while (len < 8 && text[len] != '\0') ++len;
        return {text, len};
    }
};

struct alignas(8) namestring {
    uint64_t data{};

    constexpr namestring() noexcept = default;

    constexpr namestring(std::string_view sv) noexcept {
        for (std::size_t i = 0; i < sv.size() && i < 10; ++i) {
            uint64_t code = (sv[i] == '_') ? 27ULL : static_cast<uint64_t>(sv[i] - 'a' + 1);
            data |= (code << (i * 5));
        }
    }

    constexpr uint64_t raw() const noexcept { return data; }

    constexpr bool operator==(const namestring& other) const noexcept {
        return data == other.data;
    }

    constexpr std::string funcview() const {
        std::string out;
        out.reserve(10);
        for (int i = 0; i < 10; ++i) {
            uint64_t code = (data >> (i * 5)) & 0x1FULL;
            if (code == 0) break;
            out.push_back(code == 27 ? '_' : static_cast<char>('a' + code - 1));
        }
        return out;
    }

    constexpr std::string clsview() const {
        char buf[10]{};
        int len = 0;
        for (; len < 10; ++len) {
            uint64_t code = (data >> (len * 5)) & 0x1FULL;
            if (code == 0) break;
            buf[len] = (code == 27) ? '_' : static_cast<char>('a' + code - 1);
        }

        std::string out;
        out.reserve(len);
        bool cap_next = true;

        for (int i = 0; i < len; ++i) {
            if (buf[i] != '_') {
                out.push_back(cap_next ? static_cast<char>(buf[i] - 'a' + 'A') : buf[i]);
                cap_next = false;
                continue;
            }

            int j = i;
            while (j < len && buf[j] == '_') ++j;
            int cnt = j - i;

            if (i == 0 || j == len) {
                out.append(cnt, '_');
            } else {
                out.append(cnt - 1, '_');
            }

            cap_next = true;
            i = j - 1;
        }
        return out;
    }
};
}

namespace id {

struct alignas(8) funcid {
    static constexpr uint64_t NAME_MASK = (1ULL << 50) - 1;

    uint64_t data{};

    constexpr funcid() noexcept = default;

    constexpr funcid(string::namestring name, uint8_t param_no = 0, uint8_t return_type = 0) noexcept
        : data(name.raw()
             | (static_cast<uint64_t>(param_no & 0x3F) << 50)
             | (static_cast<uint64_t>(return_type) << 56)) {}

    constexpr uint64_t raw() const noexcept { return data; }

    constexpr uint8_t param_no() const noexcept {
        return static_cast<uint8_t>((data >> 50) & 0x3FULL);
    }

    constexpr uint8_t return_type() const noexcept {
        return static_cast<uint8_t>(data >> 56);
    }

    constexpr bool operator==(const funcid& other) const noexcept {
        return data == other.data;
    }

    constexpr std::string view() const {
        string::namestring ns;
        ns.data = data & NAME_MASK;
        return ns.funcview();
    }
};

}

namespace builtin {

class flatmap {
    struct Slot {
        uint64_t key;
        uint64_t val;
    };

    static inline uint64_t hash64(uint64_t x) noexcept {
        x ^= x >> 32;
        x *= 0x9e3779b97f4a7c15ULL;
        x ^= x >> 27;
        return x;
    }

    static constexpr uint32_t INIT_BITS = 4; // 16 slots = 256 B
    uint32_t bits = INIT_BITS;
    std::size_t cap = 1ULL << INIT_BITS;
    std::size_t grow_at = (1ULL << INIT_BITS) * 3 / 4;
    std::size_t count = 0;
    Slot* table = nullptr;
    bool has_zero = false;
    uint64_t zero_val = 0;

    [[gnu::noinline]] void rehash(uint32_t new_bits) {
        std::size_t new_cap = 1ULL << new_bits;
        Slot* new_table = static_cast<Slot*>(std::calloc(new_cap, sizeof(Slot)));
        if (!new_table) std::abort();
        std::size_t new_mask = new_cap - 1;
        for (std::size_t idx = 0; idx < cap; ++idx) {
            uint64_t k = table[idx].key;
            if (k != 0) {
                std::size_t pos = static_cast<std::size_t>(hash64(k) & new_mask);
                while (new_table[pos].key != 0) {
                    pos = (pos + 1) & new_mask;
                }
                new_table[pos] = table[idx];
            }
        }
        std::free(table);
        table = new_table;
        bits = new_bits;
        cap = new_cap;
        grow_at = (new_cap * 3) >> 2;
    }

public:
    flatmap() : table(static_cast<Slot*>(std::calloc(cap, sizeof(Slot)))) {
        if (!table) std::abort();
    }
    explicit flatmap(std::size_t expected) : flatmap() { reserve(expected); }
    ~flatmap() { std::free(table); }

    flatmap(const flatmap&) = delete;
    flatmap& operator=(const flatmap&) = delete;

    void reserve(std::size_t expected) {
        if (expected < grow_at) return;
        uint32_t new_bits = bits;
        std::size_t new_cap = cap;
        while (expected >= ((new_cap * 3) >> 2) && new_bits < 32) {
            ++new_bits;
            new_cap <<= 1;
        }
        if (new_bits > bits) rehash(new_bits);
    }

    inline void clear() noexcept {
        std::memset(table, 0, cap * sizeof(Slot));
        count = 0;
        has_zero = false;
        zero_val = 0;
    }

    inline std::size_t size() const noexcept {
        return count + (has_zero ? 1 : 0);
    }

    inline void set(uint64_t key, uint64_t val) {
        if (key == 0) [[unlikely]] {
            has_zero = true;
            zero_val = val;
            return;
        }
        if (count >= grow_at) [[unlikely]] {
            rehash(bits + 1);
        }
        std::size_t mask = cap - 1;
        std::size_t pos = static_cast<std::size_t>(hash64(key) & mask);
        while (table[pos].key != 0) {
            if (table[pos].key == key) {
                table[pos].val = val;
                return;
            }
            pos = (pos + 1) & mask;
        }
        table[pos] = {key, val};
        ++count;
    }

    inline uint64_t get(uint64_t key) const noexcept {
        if (key == 0) [[unlikely]] {
            return has_zero ? zero_val : 0;
        }
        std::size_t mask = cap - 1;
        std::size_t pos = static_cast<std::size_t>(hash64(key) & mask);
        while (true) {
            uint64_t k = table[pos].key;
            if (k == key || k == 0) return table[pos].val;
            pos = (pos + 1) & mask;
        }
    }

    inline bool try_get(uint64_t key, uint64_t& out) const noexcept {
        if (key == 0) [[unlikely]] {
            if (!has_zero) return false;
            out = zero_val;
            return true;
        }
        std::size_t mask = cap - 1;
        std::size_t pos = static_cast<std::size_t>(hash64(key) & mask);
        while (true) {
            uint64_t k = table[pos].key;
            if (k == key) {
                out = table[pos].val;
                return true;
            }
            if (k == 0) return false;
            pos = (pos + 1) & mask;
        }
    }

    inline bool erase(uint64_t key) noexcept {
        if (key == 0) [[unlikely]] {
            bool had = has_zero;
            has_zero = false;
            zero_val = 0;
            return had;
        }
        std::size_t mask = cap - 1;
        std::size_t pos = static_cast<std::size_t>(hash64(key) & mask);
        while (table[pos].key != 0) {
            if (table[pos].key == key) {
                std::size_t next = (pos + 1) & mask;
                while (table[next].key != 0) {
                    std::size_t ideal = static_cast<std::size_t>(hash64(table[next].key) & mask);
                    if (((next - ideal) & mask) >= ((next - pos) & mask)) {
                        table[pos] = table[next];
                        pos = next;
                    }
                    next = (next + 1) & mask;
                }
                table[pos] = {0, 0};
                --count;
                return true;
            }
            pos = (pos + 1) & mask;
        }
        return false;
    }

    void set(const uint64_t* keys, const uint64_t* vals, std::size_t n) {
        reserve(count + n);
        for (std::size_t i = 0; i < n; ++i) set(keys[i], vals[i]);
    }

    void get(const uint64_t* keys, uint64_t* out, std::size_t n) const {
        for (std::size_t i = 0; i < n; ++i) out[i] = get(keys[i]);
    }
};

inline flatmap& globals() {
    static flatmap instance;
    return instance;
}

class FastWriter {
    static constexpr std::size_t BUF_SIZE = 1 << 16;
    char buf[BUF_SIZE];

public:
    std::size_t pos = 0;

    ~FastWriter() { flush(); }

    inline void flush() noexcept {
        if (pos > 0) {
            std::fwrite(buf, 1, pos, stdout);
            pos = 0;
        }
    }

    inline void ensure(std::size_t n) noexcept {
        if (pos + n > BUF_SIZE) [[unlikely]] {
            flush();
        }
    }

    inline char* cur() noexcept { return buf + pos; }
    inline void put_char(char c) noexcept { ensure(1); buf[pos++] = c; }
    inline void put_nl() noexcept { ensure(1); buf[pos++] = '\n'; }

    inline void write(std::string_view sv) noexcept {
        if (sv.size() >= BUF_SIZE) [[unlikely]] {
            flush();
            std::fwrite(sv.data(), 1, sv.size(), stdout);
            return;
        }
        ensure(sv.size());
        std::memcpy(buf + pos, sv.data(), sv.size());
        pos += sv.size();
    }

    inline void write(const char* s) noexcept { write(std::string_view{s}); }
    inline void write(string::shortstring s) noexcept { write(s.view()); }
    inline void write(bool b) noexcept { write(b ? std::string_view{"True"} : std::string_view{"False"}); }
    inline void write(char c) noexcept { put_char(c); }

    inline void write(uint64_t val) noexcept {
        ensure(24);
        auto [p, _] = std::to_chars(cur(), buf + BUF_SIZE, val);
        pos = static_cast<std::size_t>(p - buf);
    }

    inline void write(int64_t val) noexcept {
        ensure(24);
        auto [p, _] = std::to_chars(cur(), buf + BUF_SIZE, val);
        pos = static_cast<std::size_t>(p - buf);
    }

    inline void write(int32_t val) noexcept { write(static_cast<int64_t>(val)); }
    inline void write(uint32_t val) noexcept { write(static_cast<uint64_t>(val)); }

    inline void write(double val) noexcept {
        ensure(64);
        auto [p, _] = std::to_chars(cur(), buf + BUF_SIZE, val);
        pos = static_cast<std::size_t>(p - buf);
    }
};

inline FastWriter& writer() noexcept {
    static FastWriter instance;
    return instance;
}

class FastReader {
    static constexpr std::size_t BUF_SIZE = 1 << 16;
    char buf[BUF_SIZE];
    std::size_t pos = 0;
    std::size_t len = 0;

    [[gnu::noinline]] bool refill() noexcept {
        writer().flush(); // flush any pending output before blocking on stdin
        pos = 0;
    #if defined(__unix__) || defined(__APPLE__)
        ssize_t n = ::read(STDIN_FILENO, buf, BUF_SIZE);
        len = (n > 0) ? static_cast<std::size_t>(n) : 0;
    #elif defined(_WIN32)
        int n = ::_read(0, buf, static_cast<unsigned int>(BUF_SIZE));
        len = (n > 0) ? static_cast<std::size_t>(n) : 0;
    #else
        len = std::fread(buf, 1, BUF_SIZE, stdin);
    #endif
        return len > 0;
    }

    inline int next_char() noexcept {
        if (pos >= len) [[unlikely]] {
            if (!refill()) return -1;
        }
        return static_cast<unsigned char>(buf[pos++]);
    }

public:
    inline uint64_t read_uint64() noexcept {
        int c = next_char();
        while (c != -1 && static_cast<unsigned>(c) <= ' ') c = next_char();
        uint64_t val = 0;
        while (static_cast<unsigned>(c - '0') < 10u) {
            val = val * 10 + static_cast<uint64_t>(c - '0');
            c = next_char();
        }
        return val;
    }

    inline int64_t read_int64() noexcept {
        int c = next_char();
        while (c != -1 && static_cast<unsigned>(c) <= ' ') c = next_char();
        bool neg = false;
        if (c == '-') { neg = true; c = next_char(); }
        else if (c == '+') { c = next_char(); }
        uint64_t val = 0;
        while (static_cast<unsigned>(c - '0') < 10u) {
            val = val * 10 + static_cast<uint64_t>(c - '0');
            c = next_char();
        }
        return neg ? -static_cast<int64_t>(val) : static_cast<int64_t>(val);
    }

    inline string::shortstring read_shortstring() noexcept {
        int c = next_char();
        while (c != -1 && static_cast<unsigned>(c) <= ' ') c = next_char();
        string::shortstring ss{};
        std::size_t idx = 0;
        while (c != -1 && static_cast<unsigned>(c) > ' ') {
            if (idx < 8) ss.text[idx++] = static_cast<char>(c);
            c = next_char();
        }
        return ss;
    }

    inline std::string read_line() {
        std::string line;
        int c = next_char();
        while (c != -1 && c != '\n') {
            line.push_back(static_cast<char>(c));
            c = next_char();
        }
        if (!line.empty() && line.back() == '\r') line.pop_back();
        return line;
    }
};

inline FastReader& reader() noexcept {
    static FastReader instance;
    return instance;
}
struct alignas(8) complex {
    int32_t real{};
    int32_t imaginary{};

    constexpr uint64_t raw() const noexcept {
        return std::bit_cast<uint64_t>(*this);
    }
    constexpr bool operator==(const complex& o) const noexcept {
        return raw() == o.raw();
    }
};

struct alignas(8) shortintpack {
    int8_t data[8]{};

    constexpr uint64_t raw() const noexcept {
        return std::bit_cast<uint64_t>(*this);
    }
    constexpr bool operator==(const shortintpack& o) const noexcept {
        return raw() == o.raw();
    }
};

inline void write_custom(FastWriter& w, const complex& c) noexcept {
    w.write("(");
    w.write(static_cast<int64_t>(c.real));
    if (c.imaginary >= 0) w.write("+");
    w.write(static_cast<int64_t>(c.imaginary));
    w.write("i)");
}

inline void write_custom(FastWriter& w, const shortintpack& pack) noexcept {
    w.put_char('[');
    bool first = true;
    for (int i = 0; i < 8; ++i) {
        if (pack.data[i] == INT8_MIN) break;
        if (!first) w.write(", ");
        first = false;
        w.write(static_cast<int64_t>(pack.data[i]));
    }
    w.put_char(']');
}

template <typename... Args>
inline void print(const Args&... args) noexcept {
    auto& w = writer();
    bool first = true;
    auto emit = [&](const auto& arg) {
        if (!first) w.put_char(' ');
        first = false;
        w.write(arg);
    };
    (emit(args), ...);
    w.put_nl();
}

inline std::string input(std::string_view prompt = {}) {
    if (!prompt.empty()) {
        writer().write(prompt);
        writer().flush();
    }
    return reader().read_line();
}

}

namespace lexer {

enum class Tok : uint8_t {
    Eof = 0,
    Newline,
    Indent,
    Dedent,

    // Identifiers & Literals
    Ident,      // payload holds string::shortstring.raw() if <= 8 chars
    IntLit,     // payload holds int64_t
    FloatLit,   // payload holds double (bit_cast)
    StrLit,     // payload holds string::shortstring.raw() if <= 8 chars

    // Keywords
    Def,
    Class,
    Pass,
    Return,
    If,
    Else,
    While,
    True,
    False,

    // Operators & Punctuation
    Assign,      // =
    Arrow,       // ->
    Plus,        // +
    Minus,       // -
    Star,        // *
    Slash,       // /
    Percent,     // %
    Eq,          // ==
    Ne,          // !=
    Lt,          // <
    Le,          // <=
    Gt,          // >
    Ge,          // >=
    Colon,       // :
    Comma,       // ,
    Dot,         // .
    LParen,      // (
    RParen,      // )

    // Comments
    CommentWarn,
    CommentTodo,
    CommentColor // payload holds 24-bit RGB integer
};

struct Token {
    Tok type{Tok::Eof};
    uint32_t line{1};
    uint16_t col{1};
    uint64_t payload{0}; // holds raw data (int, shortstring raw, RGB hex, etc.)
};

class Lexer {
    std::string_view src;
    std::size_t pos{0};
    uint32_t line{1};
    uint16_t col{1};

    // Indentation stack for Python-style indentation
    uint16_t indent_stack[64]{0};
    int indent_sp{0};
    int pending_dedents{0};
    bool at_line_start{true};

    char peek() const noexcept {
        return pos < src.size() ? src[pos] : '\0';
    }

    char advance() noexcept {
        if (pos >= src.size()) return '\0';
        char c = src[pos++];
        col++;
        return c;
    }

    bool match(char expected) noexcept {
        if (peek() == expected) {
            advance();
            return true;
        }
        return false;
    }

    static bool is_alpha(char c) noexcept {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
    }

    static bool is_digit(char c) noexcept {
        return c >= '0' && c <= '9';
    }

    static bool is_hex(char c) noexcept {
        return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    }

    static uint8_t hex_val(char c) noexcept {
        if (c >= '0' && c <= '9') return static_cast<uint8_t>(c - '0');
        if (c >= 'a' && c <= 'f') return static_cast<uint8_t>(c - 'a' + 10);
        return static_cast<uint8_t>(c - 'A' + 10);
    }

public:
    explicit Lexer(std::string_view source) noexcept : src(source) {}

    Token next_token() {
        if (pending_dedents > 0) {
            pending_dedents--;
            return Token{Tok::Dedent, line, col, 0};
        }

        // Handle line start indentation
        if (at_line_start) {
            at_line_start = false;
            uint16_t spaces = 0;
            while (peek() == ' ') {
                advance();
                spaces++;
            }

            // Ignore empty lines or comments at line start
            if (peek() == '\n' || peek() == '\r' || peek() == '#') {
                // fall through to normal token loop
            } else if (spaces > indent_stack[indent_sp]) {
                indent_stack[++indent_sp] = spaces;
                return Token{Tok::Indent, line, col, spaces};
            } else if (spaces < indent_stack[indent_sp]) {
                while (indent_sp > 0 && indent_stack[indent_sp] > spaces) {
                    indent_sp--;
                    pending_dedents++;
                }
                if (pending_dedents > 0) {
                    pending_dedents--;
                    return Token{Tok::Dedent, line, col, 0};
                }
            }
        }

        // Skip horizontal whitespace inside a line
        while (peek() == ' ' || peek() == '\t') {
            advance();
        }

        uint32_t tok_line = line;
        uint16_t tok_col = col;
        char c = advance();

        if (c == '\0') {
            // Emit remaining dedents at end of file
            if (indent_sp > 0) {
                indent_sp--;
                return Token{Tok::Dedent, tok_line, tok_col, 0};
            }
            return Token{Tok::Eof, tok_line, tok_col, 0};
        }

        // Newline
        if (c == '\n' || (c == '\r' && match('\n'))) {
            line++;
            col = 1;
            at_line_start = true;
            return Token{Tok::Newline, tok_line, tok_col, 0};
        }

        // Comments (#WARNING:, #TODO:, #FFFFFF:)
        if (c == '#') {
            std::size_t start = pos;
            while (peek() != '\n' && peek() != '\0') advance();
            std::string_view comment = src.substr(start, pos - start);

            if (comment.starts_with("WARNING:")) {
                return Token{Tok::CommentWarn, tok_line, tok_col, 0};
            }
            if (comment.starts_with("TODO:")) {
                return Token{Tok::CommentTodo, tok_line, tok_col, 0};
            }
            if (comment.size() >= 7 && comment[6] == ':' && 
                is_hex(comment[0]) && is_hex(comment[1]) && is_hex(comment[2]) &&
                is_hex(comment[3]) && is_hex(comment[4]) && is_hex(comment[5])) {
                uint32_t rgb = 0;
                for (int i = 0; i < 6; ++i) rgb = (rgb << 4) | hex_val(comment[i]);
                return Token{Tok::CommentColor, tok_line, tok_col, rgb};
            }
            // Normal comment: recurse to get next real token
            return next_token();
        }

        // Operators & Punctuation
        switch (c) {
            case '(': return Token{Tok::LParen, tok_line, tok_col, 0};
            case ')': return Token{Tok::RParen, tok_line, tok_col, 0};
            case ':': return Token{Tok::Colon, tok_line, tok_col, 0};
            case ',': return Token{Tok::Comma, tok_line, tok_col, 0};
            case '.': return Token{Tok::Dot, tok_line, tok_col, 0};
            case '+': return Token{Tok::Plus, tok_line, tok_col, 0};
            case '*': return Token{Tok::Star, tok_line, tok_col, 0};
            case '/': return Token{Tok::Slash, tok_line, tok_col, 0};
            case '%': return Token{Tok::Percent, tok_line, tok_col, 0};

            case '-': {
                if (match('>')) return Token{Tok::Arrow, tok_line, tok_col, 0};
                return Token{Tok::Minus, tok_line, tok_col, 0};
            }
            case '=': {
                if (match('=')) return Token{Tok::Eq, tok_line, tok_col, 0};
                return Token{Tok::Assign, tok_line, tok_col, 0};
            }
            case '!': {
                if (match('=')) return Token{Tok::Ne, tok_line, tok_col, 0};
                break;
            }
            case '<': {
                if (match('=')) return Token{Tok::Le, tok_line, tok_col, 0};
                return Token{Tok::Lt, tok_line, tok_col, 0};
            }
            case '>': {
                if (match('=')) return Token{Tok::Ge, tok_line, tok_col, 0};
                return Token{Tok::Gt, tok_line, tok_col, 0};
            }
            case '"': case '\'': {
                char quote = c;
                std::size_t start = pos;
                while (peek() != quote && peek() != '\0' && peek() != '\n') advance();
                std::string_view text = src.substr(start, pos - start);
                if (peek() == quote) advance();
                return Token{Tok::StrLit, tok_line, tok_col, string::shortstring(text).raw()};
            }
            default: break;
        }

        // Numbers (Int or Float)
        if (is_digit(c)) {
            uint64_t val = static_cast<uint64_t>(c - '0');
            while (is_digit(peek())) {
                val = val * 10 + static_cast<uint64_t>(advance() - '0');
            }
            // Check for float dot
            if (peek() == '.' && is_digit(pos + 1 < src.size() ? src[pos + 1] : '\0')) {
                advance(); // consume '.'
                double fval = static_cast<double>(val);
                double factor = 0.1;
                while (is_digit(peek())) {
                    fval += static_cast<double>(advance() - '0') * factor;
                    factor *= 0.1;
                }
                return Token{Tok::FloatLit, tok_line, tok_col, std::bit_cast<uint64_t>(fval)};
            }
            return Token{Tok::IntLit, tok_line, tok_col, val};
        }

        // Identifiers & Keywords
        if (is_alpha(c)) {
            std::size_t start = pos - 1;
            while (is_alpha(peek()) || is_digit(peek())) advance();
            std::string_view text = src.substr(start, pos - start);

            // Keywords
            if (text == "def")    return Token{Tok::Def, tok_line, tok_col, 0};
            if (text == "class")  return Token{Tok::Class, tok_line, tok_col, 0};
            if (text == "pass")   return Token{Tok::Pass, tok_line, tok_col, 0};
            if (text == "return") return Token{Tok::Return, tok_line, tok_col, 0};
            if (text == "if")     return Token{Tok::If, tok_line, tok_col, 0};
            if (text == "else")   return Token{Tok::Else, tok_line, tok_col, 0};
            if (text == "while")  return Token{Tok::While, tok_line, tok_col, 0};
            if (text == "True")   return Token{Tok::True, tok_line, tok_col, 1};
            if (text == "False")  return Token{Tok::False, tok_line, tok_col, 0};

            // Identifier (pack <= 8 chars into shortstring)
            return Token{Tok::Ident, tok_line, tok_col, string::shortstring(text).raw()};
        }

        return Token{Tok::Eof, tok_line, tok_col, 0};
    }
};

}

namespace vm {

struct Frame {
    const uint8_t* ret_byte;
    const uint64_t* ret_data;
    uint64_t* prev_fp;
};

int run(const uint8_t* base_byte, const uint64_t* base_data) {
    const uint8_t* byte = base_byte;
    const uint64_t* data = base_data;

    uint64_t stack[4096];
    uint64_t* sp = stack;
    uint64_t* fp = stack;

    Frame frames[256];
    uint32_t frame_depth = 0;

    while (true) {
        switch (*byte++) {
        case OP_HALT: {
            builtin::writer().flush();
            return 0;
        }

        case JMP: {
            uint64_t target = *data++;
            byte = base_byte + (target >> 32);
            data = base_data + static_cast<uint32_t>(target);
            break;
        }
        case JMP_FALSE: {
            uint64_t target = *data++;
            if (*--sp == 0) {
                byte = base_byte + (target >> 32);
                data = base_data + static_cast<uint32_t>(target);
            }
            break;
        }
        case JMP_TRUE: {
            uint64_t target = *data++;
            if (*--sp != 0) {
                byte = base_byte + (target >> 32);
                data = base_data + static_cast<uint32_t>(target);
            }
            break;
        }

        case CALL: {
            uint64_t target = *data++;
            uint64_t argc = *data++;
            frames[frame_depth++] = {byte, data, fp};
            fp = sp - argc;
            byte = base_byte + (target >> 32);
            data = base_data + static_cast<uint32_t>(target);
            break;
        }
        case RET: {
            uint64_t ret_val = *--sp;
            sp = fp;
            Frame f = frames[--frame_depth];
            fp = f.prev_fp;
            byte = f.ret_byte;
            data = f.ret_data;
            *sp++ = ret_val;
            break;
        }
        case RET_VOID: {
            sp = fp;
            Frame f = frames[--frame_depth];
            fp = f.prev_fp;
            byte = f.ret_byte;
            data = f.ret_data;
            break;
        }
        case ALLOC_LOCALS: {
            sp += *data++;
            break;
        }

        case PUSH_VAL: {
            *sp++ = *data++;
            break;
        }
        case POP_VAL: {
            --sp;
            break;
        }
        case ASSIGN_VAR: {
            uint64_t key = *data++;
            uint64_t val = *data++;
            builtin::globals().set(key, val);
            break;
        }
        case LOAD_VAR: {
            *sp++ = builtin::globals().get(*data++);
            break;
        }
        case STORE_VAR: {
            builtin::globals().set(*data++, *--sp);
            break;
        }
        case LOAD_LOCAL: {
            *sp++ = fp[*data++];
            break;
        }
        case STORE_LOCAL: {
            fp[*data++] = *--sp;
            break;
        }

        case ADD_I64: {
            int64_t b = static_cast<int64_t>(*--sp);
            int64_t a = static_cast<int64_t>(sp[-1]);
            sp[-1] = static_cast<uint64_t>(a + b);
            break;
        }
        case SUB_I64: {
            int64_t b = static_cast<int64_t>(*--sp);
            int64_t a = static_cast<int64_t>(sp[-1]);
            sp[-1] = static_cast<uint64_t>(a - b);
            break;
        }
        case MUL_I64: {
            int64_t b = static_cast<int64_t>(*--sp);
            int64_t a = static_cast<int64_t>(sp[-1]);
            sp[-1] = static_cast<uint64_t>(a * b);
            break;
        }
        case DIV_I64: {
            int64_t b = static_cast<int64_t>(*--sp);
            int64_t a = static_cast<int64_t>(sp[-1]);
            sp[-1] = static_cast<uint64_t>(a / b);
            break;
        }
        case MOD_I64: {
            int64_t b = static_cast<int64_t>(*--sp);
            int64_t a = static_cast<int64_t>(sp[-1]);
            sp[-1] = static_cast<uint64_t>(a % b);
            break;
        }
        case NEG_I64: {
            sp[-1] = static_cast<uint64_t>(-static_cast<int64_t>(sp[-1]));
            break;
        }

        case EQ_I64: { uint64_t b = *--sp; sp[-1] = (sp[-1] == b); break; }
        case NE_I64: { uint64_t b = *--sp; sp[-1] = (sp[-1] != b); break; }
        case LT_I64: { int64_t b = static_cast<int64_t>(*--sp); sp[-1] = (static_cast<int64_t>(sp[-1]) < b); break; }
        case LE_I64: { int64_t b = static_cast<int64_t>(*--sp); sp[-1] = (static_cast<int64_t>(sp[-1]) <= b); break; }
        case GT_I64: { int64_t b = static_cast<int64_t>(*--sp); sp[-1] = (static_cast<int64_t>(sp[-1]) > b); break; }
        case GE_I64: { int64_t b = static_cast<int64_t>(*--sp); sp[-1] = (static_cast<int64_t>(sp[-1]) >= b); break; }

        case ADD_F64: {
            double b = std::bit_cast<double>(*--sp);
            double a = std::bit_cast<double>(sp[-1]);
            sp[-1] = std::bit_cast<uint64_t>(a + b);
            break;
        }
        case SUB_F64: {
            double b = std::bit_cast<double>(*--sp);
            double a = std::bit_cast<double>(sp[-1]);
            sp[-1] = std::bit_cast<uint64_t>(a - b);
            break;
        }
        case MUL_F64: {
            double b = std::bit_cast<double>(*--sp);
            double a = std::bit_cast<double>(sp[-1]);
            sp[-1] = std::bit_cast<uint64_t>(a * b);
            break;
        }
        case DIV_F64: {
            double b = std::bit_cast<double>(*--sp);
            double a = std::bit_cast<double>(sp[-1]);
            sp[-1] = std::bit_cast<uint64_t>(a / b);
            break;
        }
        case LT_F64: {
            double b = std::bit_cast<double>(*--sp);
            double a = std::bit_cast<double>(sp[-1]);
            sp[-1] = (a < b);
            break;
        }
        case GT_F64: {
            double b = std::bit_cast<double>(*--sp);
            double a = std::bit_cast<double>(sp[-1]);
            sp[-1] = (a > b);
            break;
        }

        case NOT_BOOL: {
            sp[-1] = (*sp == 0 ? 0 : 0); // clean fix below
            sp[-1] = (sp[-1] == 0);
            break;
        }

        case PRINT_I64:  { builtin::print(static_cast<int64_t>(*--sp)); break; }
        case PRINT_F64:  { builtin::print(std::bit_cast<double>(*--sp)); break; }
        case PRINT_BOOL: { builtin::print((*--sp) != 0); break; }
        case PRINT_STR8: { builtin::print(std::bit_cast<string::shortstring>(*--sp)); break; }
        case INPUT_I64:  { *sp++ = static_cast<uint64_t>(builtin::reader().read_int64()); break; }
        case INPUT_STR8: { *sp++ = builtin::reader().read_shortstring().raw(); break; }

        default:
            return 1;
        }
    }
}

}

int main() {
    // Variable keys packed into 8B shortstrings
    uint64_t k_number1 = string::shortstring("number1").raw();
    uint64_t k_mynum   = string::shortstring("mynum").raw();

    // 1-byte Opcode Stream
    const uint8_t byte_code[] = {
        ASSIGN_VAR,   // number1 = 45
        LOAD_VAR,     // push number1 (45)
        PUSH_VAL,     // push 1
        ADD_I64,      // 45 + 1 -> pushes 46
        STORE_VAR,    // mynum = 46
        LOAD_VAR,     // push mynum
        PRINT_I64,    // print(mynum)
        OP_HALT       // exit
    };

    // 8-byte Aligned Operand Stream
    const uint64_t data_pool[] = {
        k_number1,    // for ASSIGN_VAR: key
        45,           // for ASSIGN_VAR: value
        k_number1,    // for LOAD_VAR: key
        1,            // for PUSH_VAL: literal 1
        k_mynum,      // for STORE_VAR: key
        k_mynum       // for LOAD_VAR: key
    };

    // Run VM
    int exit_code = vm::run(byte_code, data_pool);

    // Verify globals() received the value correctly in flatmap
    uint64_t mynum_in_globals = builtin::globals().get(k_mynum);
    builtin::print("globals check: mynum =", static_cast<int64_t>(mynum_in_globals));

    return exit_code;
}