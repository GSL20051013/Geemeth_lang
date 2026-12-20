#include <bit>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <cstddef>

#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#elif defined(_WIN32)
#include <io.h>
#endif

namespace GSL{

struct alignas(8) data {
    uint64_t value{};

    constexpr data() noexcept = default;
    constexpr data(uint64_t v) noexcept : value(v) {}

    constexpr uint64_t raw() const noexcept { return value; }
    constexpr bool operator==(const data& o) const noexcept { return value == o.value; }
    constexpr bool operator!=(const data& o) const noexcept { return value != o.value; }

    constexpr uint64_t get_bits(int start, int count) const noexcept {
        uint64_t mask = (count >= 64) ? ~0ULL : ((1ULL << count) - 1);
        return (value >> start) & mask;
    }

    constexpr void set_bits(int start, int count, uint64_t val) noexcept {
        uint64_t mask = (count >= 64) ? ~0ULL : ((1ULL << count) - 1);
        value = (value & ~(mask << start)) | ((val & mask) << start);
    }
};

template <typename T>
struct frozenarray {
    T* buffer{nullptr};
    std::size_t count{0};

    constexpr frozenarray() noexcept = default;

    constexpr frozenarray(const T*& ptr, std::size_t size) noexcept
        : buffer(const_cast<T*>(ptr)), count(size) {
        ptr += size;
    }

    constexpr frozenarray(T* ptr, std::size_t size) noexcept
        : buffer(ptr), count(size) {}

    constexpr T& operator[](std::size_t idx) noexcept { return buffer[idx]; }
    constexpr const T& operator[](std::size_t idx) const noexcept { return buffer[idx]; }

    constexpr T* data_ptr() noexcept { return buffer; }
    constexpr const T* data_ptr() const noexcept { return buffer; }
    constexpr std::size_t size() const noexcept { return count; }
};

template <typename T, std::size_t MaxCapacity = 512>

struct stackarray {
    T buffer[MaxCapacity]{};
    std::size_t count{0};

    constexpr stackarray() noexcept = default;

    inline void load_bulk(const T*& src, std::size_t size) noexcept {
        if (size > MaxCapacity) size = MaxCapacity;
        count = size;
        std::memcpy(buffer, src, size * sizeof(T));
        src += size;
    }

    constexpr T& operator[](std::size_t idx) noexcept { return buffer[idx]; }
    constexpr const T& operator[](std::size_t idx) const noexcept { return buffer[idx]; }

    constexpr T* data_ptr() noexcept { return buffer; }
    constexpr const T* data_ptr() const noexcept { return buffer; }
    constexpr std::size_t size() const noexcept { return count; }
    constexpr void clear() noexcept { count = 0; }
};

using frozendata  = frozenarray<data>;
using frozenbytes = frozenarray<uint8_t>;
using dataarray   = stackarray<data,512>;
using bytearray   = stackarray<uint8_t, 1024>;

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
        if (pos + n > BUF_SIZE) [[unlikely]] flush();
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
        writer().flush();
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
    inline int64_t read_int64() noexcept {
        int c = next_char();
        while (c != -1 && static_cast<unsigned>(c) <= ' ') c = next_char();
        bool neg = false;
        if (c == '-') { neg = true; c = next_char(); }
        uint64_t val = 0;
        while (static_cast<unsigned>(c - '0') < 10u) {
            val = val * 10 + static_cast<uint64_t>(c - '0');
            c = next_char();
        }
        return neg ? -static_cast<int64_t>(val) : static_cast<int64_t>(val);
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

class flatmap {
    struct Slot { uint64_t key; uint64_t val; };

    static inline uint64_t hash64(uint64_t x) noexcept {
        x ^= x >> 32;
        x *= 0x9e3779b97f4a7c15ULL;
        x ^= x >> 27;
        return x;
    }

    static constexpr uint32_t INIT_BITS = 4;
    uint32_t bits = INIT_BITS;
    std::size_t cap = 1ULL << INIT_BITS;
    std::size_t grow_at = (1ULL << INIT_BITS) * 3 / 4;
    std::size_t count = 0;
    Slot* table = nullptr;
    bool has_zero = false;
    uint64_t zero_val = 0;

    void rehash(uint32_t new_bits) {
        std::size_t new_cap = 1ULL << new_bits;
        Slot* new_table = static_cast<Slot*>(std::calloc(new_cap, sizeof(Slot)));
        if (!new_table) std::abort();
        std::size_t new_mask = new_cap - 1;
        for (std::size_t idx = 0; idx < cap; ++idx) {
            uint64_t k = table[idx].key;
            if (k != 0) {
                std::size_t pos = static_cast<std::size_t>(hash64(k) & new_mask);
                while (new_table[pos].key != 0) pos = (pos + 1) & new_mask;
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
    ~flatmap() { std::free(table); }

    inline void set(data key, data val) {
        uint64_t k = key.raw();
        uint64_t v = val.raw();
        if (k == 0) [[unlikely]] { has_zero = true; zero_val = v; return; }
        if (count >= grow_at) [[unlikely]] rehash(bits + 1);
        std::size_t mask = cap - 1;
        std::size_t pos = static_cast<std::size_t>(hash64(k) & mask);
        while (table[pos].key != 0) {
            if (table[pos].key == k) { table[pos].val = v; return; }
            pos = (pos + 1) & mask;
        }
        table[pos] = {k, v};
        ++count;
    }

    inline data get(data key) const noexcept {
        uint64_t k = key.raw();
        if (k == 0) [[unlikely]] return data(has_zero ? zero_val : 0);
        std::size_t mask = cap - 1;
        std::size_t pos = static_cast<std::size_t>(hash64(k) & mask);
        while (true) {
            uint64_t tk = table[pos].key;
            if (tk == k || tk == 0) return data(table[pos].val);
            pos = (pos + 1) & mask;
        }
    }
};

inline flatmap& globals() {
    static flatmap instance;
    return instance;
}

}
