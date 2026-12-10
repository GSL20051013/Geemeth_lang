#include <bit>
#include <cstdint>
#include <string>
#include <string_view>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <charconv>
#include <cstddef>

#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#elif defined(_WIN32)
#include <io.h>
#endif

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

template <typename... Args>
inline void print(const Args&... args) noexcept {
    auto& w = writer();
    bool first = true;
    ((first ? (first = false) : w.put_char(' '), w.write(args)), ...);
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