#include <bit>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#elif defined(_WIN32)
#include <io.h>
#endif

namespace GSL {

inline constexpr char STR_END = '\0';

struct alignas(8) BinHeader {
    char     magic[4]          = {'G', 'S', 'L', 'B'};
    uint16_t version           = 1;
    uint16_t flags             = 0;
    uint32_t global_slot_count = 0;
    uint32_t byte_code_size    = 0;
    uint32_t data_pool_count   = 0;
    uint32_t string_pool_size  = 0;
    uint32_t entry_point       = 0;
    uint32_t reserved          = 0;

    static constexpr uint16_t FLAG_NEEDS_DICT = 1 << 0;
    constexpr bool needs_dict() const noexcept {
        return (flags & FLAG_NEEDS_DICT) != 0;
    }
};

static_assert(sizeof(BinHeader) == 32, "Header must be strictly 32 bytes");


template <typename T = uint64_t>
struct data {

    T value{};

    constexpr data() noexcept = default;
    constexpr data(T v) noexcept : value(v) {}
    static inline data from_ptr(const void* p) noexcept requires (sizeof(T) == 8) {
        return data(static_cast<uint64_t>(reinterpret_cast<std::uintptr_t>(p)));
    }
    template <typename Ptr = const char*>
    inline Ptr as_ptr() const noexcept requires (sizeof(T) == 8) {
        return reinterpret_cast<Ptr>(static_cast<std::uintptr_t>(value));
    }
    constexpr T raw() const noexcept { return value; }
    constexpr bool operator==(const data& o) const noexcept { return value == o.value; }
    constexpr bool operator!=(const data& o) const noexcept { return value != o.value; }
    inline const char* as_chars() const noexcept { return reinterpret_cast<const char*>(&value); }
    constexpr T get_bits(int start, int count) const noexcept {
        constexpr int total_bits = static_cast<int>(sizeof(T) * 8);
        uint64_t mask = (count >= total_bits) ? ~0ULL : ((1ULL << count) - 1);
        return static_cast<T>((static_cast<uint64_t>(value) >> start) & mask);
    }
    constexpr void set_bits(int start, int count, uint64_t val) noexcept {
        constexpr int total_bits = static_cast<int>(sizeof(T) * 8);
        uint64_t mask = (count >= total_bits) ? ~0ULL : ((1ULL << count) - 1);
        uint64_t v = static_cast<uint64_t>(value);
        v = (v & ~(mask << start)) | ((val & mask) << start);
        value = static_cast<T>(v);
    }
};


using data8  = data<uint8_t>;
using data16 = data<uint16_t>;
using data32 = data<uint32_t>;
using data64 = data<uint64_t>;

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

using frozendata  = frozenarray<data64>;
using frozenbytes = frozenarray<data8>;
using dataarray   = stackarray<data64, 512>;
using bytearray   = stackarray<data8, 1024>;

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

    inline void write_stream(const char* s, char magic = STR_END) noexcept {
        if (!s) [[unlikely]] return;
        while (*s != magic) {
            put_char(*s++);
        }
    }

    inline void write_stream(data64 ptr, char magic = STR_END) noexcept {
        write_stream(ptr.as_ptr(), magic);
    }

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

    inline void write(const char* s) noexcept { write_stream(s, '\0'); }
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
    char line_buf[BUF_SIZE];
    std::size_t pos = 0;
    std::size_t len = 0;
    std::size_t line_pos = 0;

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

    inline data64 read_stream(char magic = STR_END) noexcept {
        if (line_pos > (BUF_SIZE - 4096)) [[unlikely]] line_pos = 0;
        std::size_t start = line_pos;

        int c = next_char();
        while (c != -1 && c != '\n') {
            if (c != '\r' && line_pos < BUF_SIZE - 1) {
                line_buf[line_pos++] = static_cast<char>(c);
            }
            c = next_char();
        }
        line_buf[line_pos++] = magic;
        return data64::from_ptr(line_buf + start);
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

inline data64 input(data64 prompt = {}, char magic = STR_END) noexcept {
    if (prompt.raw() != 0) {
        writer().write_stream(prompt, magic);
        writer().flush();
    }
    return reader().read_stream(magic);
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

    inline void set(data64 key, data64 val) {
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

    inline data64 get(data64 key) const noexcept {
        uint64_t k = key.raw();
        if (k == 0) [[unlikely]] return data64(has_zero ? zero_val : 0);
        std::size_t mask = cap - 1;
        std::size_t pos = static_cast<std::size_t>(hash64(k) & mask);
        while (true) {
            uint64_t tk = table[pos].key;
            if (tk == k || tk == 0) return data64(table[pos].val);
            pos = (pos + 1) & mask;
        }
    }
};

inline flatmap& globals() {
    static flatmap instance;
    return instance;
}

}