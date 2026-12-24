#pragma once
#include <algorithm>
#include <bit>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#endif

#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#elif defined(_WIN32)
#include <io.h>
#endif

namespace Geemeth {

class FastWriter {
    static constexpr size_t BUF_SIZE = 1 << 16;
    char buf[BUF_SIZE];
public:
    size_t pos = 0;
    ~FastWriter() { flush(); }

    inline void flush() noexcept {
        if (pos > 0) {
#if defined(__unix__) || defined(__APPLE__)
            [[maybe_unused]] auto _ = ::write(STDOUT_FILENO, buf, pos);
#elif defined(_WIN32)
            ::_write(1, buf, static_cast<unsigned int>(pos));
#endif
            pos = 0;
        }
    }
    inline void ensure(size_t n) noexcept { if (pos + n > BUF_SIZE) flush(); }
    inline void put_char(char c) noexcept { ensure(1); buf[pos++] = c; }
    inline void put_nl() noexcept { ensure(1); buf[pos++] = '\n'; }

    inline void write_bytes(const char* p, size_t n) noexcept {
        while (n > 0) {
            size_t chunk = std::min(n, BUF_SIZE - pos);
            if (chunk == 0) { flush(); chunk = std::min(n, BUF_SIZE); }
            std::memcpy(buf + pos, p, chunk);
            pos += chunk;
            p += chunk;
            n -= chunk;
        }
    }
    inline void write_str(const char* s) noexcept {
        if (!s) return;
        write_bytes(s, std::strlen(s));
    }
    inline void write_str8(uint64_t d) noexcept {
        uint64_t z = (d - 0x0101010101010101ULL) & ~d & 0x8080808080808080ULL;
        size_t len = z ? static_cast<size_t>(std::countr_zero(z) >> 3) : 8;
        ensure(8);
        std::memcpy(buf + pos, &d, 8);
        pos += len;
    }
    inline void write_i64(int64_t val) noexcept {
        ensure(24);
        auto [p, _] = std::to_chars(buf + pos, buf + BUF_SIZE, val);
        pos = static_cast<size_t>(p - buf);
    }
    inline void write_f64(double val) noexcept {
        ensure(32);
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
        auto [p, _] = std::to_chars(buf + pos, buf + BUF_SIZE, val);
        pos = static_cast<size_t>(p - buf);
#else
        int n = std::snprintf(buf + pos, BUF_SIZE - pos, "%.15g", val);
        if (n > 0) pos += static_cast<size_t>(n);
#endif
    }
};

inline FastWriter& writer() noexcept { static FastWriter instance; return instance; }
inline std::mutex& warn_mutex() noexcept { static std::mutex m; return m; }

inline void emit_warning(const char* msg) noexcept {
    std::lock_guard<std::mutex> lk(warn_mutex());
    writer().flush();
    std::fprintf(stderr, "%s\n", msg);
    std::fflush(stderr);
}

class FastReader {
    static constexpr size_t BUF_SIZE = 1 << 16;
    char buf[BUF_SIZE];
    size_t pos = 0, len = 0;

    bool refill() noexcept {
        writer().flush();
        pos = 0;
#if defined(__unix__) || defined(__APPLE__)
        ssize_t n = ::read(STDIN_FILENO, buf, BUF_SIZE);
        len = (n > 0) ? static_cast<size_t>(n) : 0;
#elif defined(_WIN32)
        int n = ::_read(0, buf, static_cast<unsigned int>(BUF_SIZE));
        len = (n > 0) ? static_cast<size_t>(n) : 0;
#endif
        return len > 0;
    }

    inline int next_char() noexcept {
        if (pos >= len) { if (!refill()) return -1; }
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

    inline double read_f64() noexcept {
        char tmp[64];
        size_t i = 0;
        int c = next_char();
        while (c != -1 && static_cast<unsigned>(c) <= ' ') c = next_char();
        while (c != -1 && static_cast<unsigned>(c) > ' ' && i < 63) {
            tmp[i++] = static_cast<char>(c);
            c = next_char();
        }
        tmp[i] = '\0';
        return std::strtod(tmp, nullptr);
    }

    inline std::string read_line() noexcept {
        std::string out;
        int c = next_char();
        while (c != -1 && c != '\n') {
            if (c != '\r') out.push_back(static_cast<char>(c));
            c = next_char();
        }
        return out;
    }
};

inline FastReader& reader() noexcept { static FastReader instance; return instance; }

inline uint64_t now_ns() noexcept {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()
        ).count()
    );
}

static inline void cpu_pause() noexcept {
#if defined(__x86_64__) || defined(_M_X64)
    _mm_pause();
#elif defined(__aarch64__)
    asm volatile("yield" ::: "memory");
#else
    std::this_thread::yield();
#endif
}

inline uint64_t g_compute_start_ns = 0;

struct ListObj {
    int64_t  len;
    int64_t  cap;
    int64_t* data;
};

struct ListAllocator {
    std::vector<ListObj*> lists;
    ~ListAllocator() {
        for (ListObj* l : lists) {
            delete[] l->data;
            delete l;
        }
    }
};
inline ListAllocator& list_alloc() noexcept { thread_local ListAllocator inst; return inst; }

struct StrAllocator {
    std::vector<uint64_t*> chunks;
    ~StrAllocator() { for (uint64_t* p : chunks) delete[] p; }
};
inline StrAllocator& str_alloc() noexcept { thread_local StrAllocator inst; return inst; }

struct ObjAllocator {
    std::vector<int64_t*> objs;
    ~ObjAllocator() { for (int64_t* p : objs) delete[] p; }
};
inline ObjAllocator& obj_alloc() noexcept { thread_local ObjAllocator inst; return inst; }

inline int64_t alloc_str_bytes(const char* src, int64_t len) noexcept {
    if (len < 0) len = 0;
    size_t n_chunks = static_cast<size_t>((len + 7) >> 3);
    if (n_chunks == 0) n_chunks = 1;
    uint64_t* raw = new uint64_t[n_chunks + 1]();
    raw[0] = static_cast<uint64_t>(len);
    if (len > 0 && src) std::memcpy(raw + 1, src, static_cast<size_t>(len));
    str_alloc().chunks.push_back(raw);
    return reinterpret_cast<int64_t>(raw + 1);
}

inline uint64_t str_chunk_hash(int64_t ptr) noexcept {
    if (!ptr) return 0;
    const uint64_t* p = reinterpret_cast<const uint64_t*>(ptr);
    int64_t blen = static_cast<int64_t>(p[-1]);
    size_t n = static_cast<size_t>((blen + 7) >> 3);
    uint64_t h = static_cast<uint64_t>(blen) * 0x9e3779b97f4a7c15ULL;
    for (size_t i = 0; i < n; ++i) {
        uint64_t x = p[i];
        x ^= x >> 32; x *= 0x9e3779b97f4a7c15ULL; x ^= x >> 27;
        h ^= x + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
    }
    return h;
}

inline bool str_chunk_eq(int64_t a, int64_t b) noexcept {
    if (a == b) return true;
    if (!a || !b) return false;
    const uint64_t* pa = reinterpret_cast<const uint64_t*>(a);
    const uint64_t* pb = reinterpret_cast<const uint64_t*>(b);
    if (pa[-1] != pb[-1]) return false;
    size_t n = static_cast<size_t>((pa[-1] + 7) >> 3);
    for (size_t i = 0; i < n; ++i) if (pa[i] != pb[i]) return false;
    return true;
}

class FlatMap {
    struct Slot { uint64_t key; uint64_t val; };
    static inline uint64_t hash64(uint64_t x) noexcept {
        x ^= x >> 32;
        x *= 0x9e3779b97f4a7c15ULL;
        x ^= x >> 27;
        return x;
    }
    static constexpr uint32_t INIT_BITS = 4;
    uint32_t bits = INIT_BITS;
    size_t cap = 1ULL << INIT_BITS, grow_at = (1ULL << INIT_BITS) * 3 / 4, count = 0;
    Slot* table = nullptr;
    bool has_zero = false;
    uint64_t zero_val = 0;

    inline uint64_t key_hash(uint64_t k) const noexcept {
        return str_keys ? str_chunk_hash(static_cast<int64_t>(k)) : hash64(k);
    }
    inline bool key_eq(uint64_t a, uint64_t b) const noexcept {
        return str_keys ? str_chunk_eq(static_cast<int64_t>(a), static_cast<int64_t>(b)) : (a == b);
    }

    void rehash(uint32_t new_bits) {
        size_t new_cap = 1ULL << new_bits;
        Slot* new_table = static_cast<Slot*>(std::calloc(new_cap, sizeof(Slot)));
        if (!new_table) std::abort();
        size_t new_mask = new_cap - 1;
        for (size_t idx = 0; idx < cap; ++idx) {
            uint64_t k = table[idx].key;
            if (k != 0) {
                size_t pos = static_cast<size_t>(key_hash(k) & new_mask);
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
    bool str_keys = false;

    explicit FlatMap(bool is_str_keys = false)
        : table(static_cast<Slot*>(std::calloc(cap, sizeof(Slot)))), str_keys(is_str_keys) {
        if (!table) std::abort();
    }
    ~FlatMap() { std::free(table); }
    FlatMap(const FlatMap&) = delete;
    FlatMap& operator=(const FlatMap&) = delete;

    inline int64_t size() const noexcept {
        return static_cast<int64_t>(count) + (has_zero ? 1 : 0);
    }

    inline void set(uint64_t k, uint64_t v) {
        if (k == 0) [[unlikely]] { has_zero = true; zero_val = v; return; }
        if (count >= grow_at) [[unlikely]] rehash(bits + 1);
        size_t mask = cap - 1, pos = static_cast<size_t>(key_hash(k) & mask);
        while (table[pos].key != 0) {
            if (key_eq(table[pos].key, k)) { table[pos].val = v; return; }
            pos = (pos + 1) & mask;
        }
        table[pos] = {k, v};
        ++count;
    }

    inline bool try_get(uint64_t k, uint64_t& out) const noexcept {
        if (k == 0) [[unlikely]] { if (!has_zero) return false; out = zero_val; return true; }
        size_t mask = cap - 1, pos = static_cast<size_t>(key_hash(k) & mask);
        while (true) {
            uint64_t tk = table[pos].key;
            if (tk == 0) return false;
            if (key_eq(tk, k)) { out = table[pos].val; return true; }
            pos = (pos + 1) & mask;
        }
    }

    inline bool erase(uint64_t k, uint64_t& out) noexcept {
        if (k == 0) [[unlikely]] {
            if (!has_zero) return false;
            out = zero_val;
            has_zero = false;
            zero_val = 0;
            return true;
        }
        size_t mask = cap - 1, pos = static_cast<size_t>(key_hash(k) & mask);
        while (true) {
            uint64_t tk = table[pos].key;
            if (tk == 0) return false;
            if (key_eq(tk, k)) break;
            pos = (pos + 1) & mask;
        }
        out = table[pos].val;
        --count;
        size_t hole = pos;
        size_t cur = (hole + 1) & mask;
        while (table[cur].key != 0) {
            size_t home = static_cast<size_t>(key_hash(table[cur].key) & mask);
            if (((cur - home) & mask) >= ((cur - hole) & mask)) {
                table[hole] = table[cur];
                hole = cur;
            }
            cur = (cur + 1) & mask;
        }
        table[hole] = {0, 0};
        return true;
    }

    int64_t to_key_list() const noexcept {
        int64_t n = size();
        int64_t cap_n = std::max<int64_t>(8, n);
        int64_t* buf = new int64_t[static_cast<size_t>(cap_n)]();
        int64_t wi = 0;
        if (has_zero) buf[wi++] = 0;
        for (size_t i = 0; i < cap; ++i) {
            if (table[i].key != 0) buf[wi++] = static_cast<int64_t>(table[i].key);
        }
        ListObj* lo = new ListObj{n, cap_n, buf};
        list_alloc().lists.push_back(lo);
        return reinterpret_cast<int64_t>(lo);
    }

    void print_debug() const noexcept {
        writer().put_char('{');
        bool first = true;
        auto emit_kv = [&](uint64_t k, uint64_t v) {
            if (!first) writer().write_str(", ");
            first = false;
            if (str_keys) {
                writer().put_char('\'');
                const uint64_t* p = reinterpret_cast<const uint64_t*>(k);
                if (p) writer().write_bytes(reinterpret_cast<const char*>(p), static_cast<size_t>(p[-1]));
                writer().put_char('\'');
            } else {
                writer().write_i64(static_cast<int64_t>(k));
            }
            writer().write_str(": ");
            writer().write_i64(static_cast<int64_t>(v));
        };
        if (has_zero) emit_kv(0, zero_val);
        for (size_t i = 0; i < cap; ++i) {
            if (table[i].key != 0) emit_kv(table[i].key, table[i].val);
        }
        writer().put_char('}');
    }
};

struct DictAllocator {
    std::vector<FlatMap*> maps;
    ~DictAllocator() { for (FlatMap* m : maps) delete m; }
};
inline DictAllocator& dict_alloc() noexcept { thread_local DictAllocator inst; return inst; }

inline uint64_t& rng_state() noexcept {
    thread_local uint64_t s = 0x9e3779b97f4a7c15ULL ^
        static_cast<uint64_t>(std::hash<std::thread::id>{}(std::this_thread::get_id()));
    return s;
}
inline uint64_t next_rand_u64() noexcept {
    uint64_t& x = rng_state();
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    return x * 0x2545F4914F6CDD1DULL;
}

extern "C" {
    inline int64_t gsl_bridge_input() noexcept {
        int64_t v = reader().read_int64();
        g_compute_start_ns = now_ns();
        return v;
    }
    inline int64_t gsl_bridge_input_f64() noexcept {
        double v = reader().read_f64();
        g_compute_start_ns = now_ns();
        return std::bit_cast<int64_t>(v);
    }
    inline int64_t gsl_bridge_input_str() noexcept {
        std::string line = reader().read_line();
        g_compute_start_ns = now_ns();
        return alloc_str_bytes(line.data(), static_cast<int64_t>(line.size()));
    }
    inline void gsl_bridge_print_i64(int64_t v) noexcept { writer().write_i64(v); }
    inline void gsl_bridge_print_f64(int64_t bits) noexcept { writer().write_f64(std::bit_cast<double>(bits)); }
    inline void gsl_bridge_print_bool(int64_t v) noexcept { writer().write_str(v ? "True" : "False"); }
    inline void gsl_bridge_print_none() noexcept { writer().write_str("None"); }
    inline void gsl_bridge_print_str(const char* s) noexcept { writer().write_str(s); }
    inline void gsl_bridge_print_str8(uint64_t d) noexcept { writer().write_str8(d); }
    inline void gsl_bridge_print_str_arr(int64_t ptr) noexcept {
        if (!ptr) return;
        const uint64_t* p = reinterpret_cast<const uint64_t*>(ptr);
        int64_t blen = static_cast<int64_t>(p[-1]);
        writer().write_bytes(reinterpret_cast<const char*>(p), static_cast<size_t>(blen));
    }
    inline void gsl_bridge_print_list(int64_t ptr) noexcept {
        auto* lo = reinterpret_cast<ListObj*>(ptr);
        writer().put_char('[');
        if (lo) {
            for (int64_t i = 0; i < lo->len; ++i) {
                if (i > 0) writer().write_str(", ");
                writer().write_i64(lo->data[i]);
            }
        }
        writer().put_char(']');
    }
    inline void gsl_bridge_print_dict(int64_t ptr) noexcept {
        auto* m = reinterpret_cast<FlatMap*>(ptr);
        if (m) m->print_debug();
        else writer().write_str("{}");
    }
    inline void gsl_bridge_print_sp() noexcept { writer().put_char(' '); }
    inline void gsl_bridge_print_nl() noexcept { writer().put_nl(); writer().flush(); }

    inline int64_t gsl_bridge_div0() noexcept {
        emit_warning("[Geemeth Warning] ZeroDivisionError: integer division or modulo by zero (returning 0)");
        return 0;
    }

    inline int64_t gsl_bridge_len_str8(uint64_t d) noexcept {
        uint64_t z = (d - 0x0101010101010101ULL) & ~d & 0x8080808080808080ULL;
        return z ? static_cast<int64_t>(std::countr_zero(z) >> 3) : 8;
    }
    inline uint64_t gsl_bridge_concat_str8(uint64_t a, uint64_t b) noexcept {
        int64_t la = gsl_bridge_len_str8(a);
        if (la >= 8) return a;
        uint64_t mask = (1ULL << (la * 8)) - 1ULL;
        return (a & mask) | (b << (la * 8));
    }
    inline int64_t gsl_bridge_str8_to_str(uint64_t d) noexcept {
        int64_t len = gsl_bridge_len_str8(d);
        return alloc_str_bytes(reinterpret_cast<const char*>(&d), len);
    }
    inline int64_t gsl_bridge_str_cat(int64_t a_ptr, int64_t b_ptr) noexcept {
        int64_t la = a_ptr ? static_cast<int64_t>(reinterpret_cast<const uint64_t*>(a_ptr)[-1]) : 0;
        int64_t lb = b_ptr ? static_cast<int64_t>(reinterpret_cast<const uint64_t*>(b_ptr)[-1]) : 0;
        int64_t total = la + lb;
        size_t n_chunks = static_cast<size_t>((total + 7) >> 3);
        if (n_chunks == 0) n_chunks = 1;
        uint64_t* raw = new uint64_t[n_chunks + 1]();
        raw[0] = static_cast<uint64_t>(total);
        char* dst = reinterpret_cast<char*>(raw + 1);
        if (la > 0) std::memcpy(dst, reinterpret_cast<const char*>(a_ptr), static_cast<size_t>(la));
        if (lb > 0) std::memcpy(dst + la, reinterpret_cast<const char*>(b_ptr), static_cast<size_t>(lb));
        str_alloc().chunks.push_back(raw);
        return reinterpret_cast<int64_t>(raw + 1);
    }
    inline int64_t gsl_bridge_str_eq(int64_t a_ptr, int64_t b_ptr) noexcept {
        return str_chunk_eq(a_ptr, b_ptr) ? 1 : 0;
    }
    inline int64_t gsl_bridge_str_eq_str8(int64_t a_ptr, uint64_t d) noexcept {
        int64_t la = a_ptr ? static_cast<int64_t>(reinterpret_cast<const uint64_t*>(a_ptr)[-1]) : 0;
        int64_t lb = gsl_bridge_len_str8(d);
        if (la != lb) return 0;
        if (la == 0) return 1;
        return (*reinterpret_cast<const uint64_t*>(a_ptr) == d) ? 1 : 0;
    }
    inline int64_t gsl_bridge_str_in(int64_t sub_ptr, int64_t hay_ptr) noexcept {
        int64_t ls = sub_ptr ? static_cast<int64_t>(reinterpret_cast<const uint64_t*>(sub_ptr)[-1]) : 0;
        int64_t lh = hay_ptr ? static_cast<int64_t>(reinterpret_cast<const uint64_t*>(hay_ptr)[-1]) : 0;
        if (ls == 0) return 1;
        if (ls > lh) return 0;
        std::string_view sv(reinterpret_cast<const char*>(hay_ptr), static_cast<size_t>(lh));
        std::string_view nd(reinterpret_cast<const char*>(sub_ptr), static_cast<size_t>(ls));
        return sv.find(nd) != std::string_view::npos ? 1 : 0;
    }
    inline int64_t gsl_bridge_str8_at(uint64_t d, int64_t idx) noexcept {
        int64_t len = gsl_bridge_len_str8(d);
        int64_t i = idx < 0 ? (idx + len) : idx;
        if (i < 0 || i >= len) {
            char buf[96];
            std::snprintf(buf, sizeof(buf), "[Geemeth Warning] IndexError: string index %lld out of bounds (len=%lld)",
                          static_cast<long long>(idx), static_cast<long long>(len));
            emit_warning(buf);
            return 0;
        }
        return static_cast<int64_t>((d >> (i * 8)) & 0xFFULL);
    }
    inline int64_t gsl_bridge_str_at(int64_t ptr, int64_t idx) noexcept {
        int64_t len = ptr ? static_cast<int64_t>(reinterpret_cast<const uint64_t*>(ptr)[-1]) : 0;
        int64_t i = idx < 0 ? (idx + len) : idx;
        if (i < 0 || i >= len) {
            char buf[96];
            std::snprintf(buf, sizeof(buf), "[Geemeth Warning] IndexError: string index %lld out of bounds (len=%lld)",
                          static_cast<long long>(idx), static_cast<long long>(len));
            emit_warning(buf);
            return 0;
        }
        const uint64_t* chunks = reinterpret_cast<const uint64_t*>(ptr);
        return static_cast<int64_t>((chunks[i >> 3] >> ((i & 7) * 8)) & 0xFFULL);
    }
    inline int64_t gsl_bridge_str8_slice(uint64_t d, int64_t st, int64_t en) noexcept {
        int64_t len = gsl_bridge_len_str8(d);
        if (st < 0) st += len;
        if (en < 0) en += len;
        if (st < 0) st = 0;
        if (en > len) en = len;
        if (en <= st) return 0;
        int64_t n = en - st;
        uint64_t mask = (n >= 8) ? ~0ULL : ((1ULL << (n * 8)) - 1ULL);
        return static_cast<int64_t>((d >> (st * 8)) & mask);
    }
    inline int64_t gsl_bridge_str_slice(int64_t ptr, int64_t st, int64_t en) noexcept {
        int64_t len = ptr ? static_cast<int64_t>(reinterpret_cast<const uint64_t*>(ptr)[-1]) : 0;
        if (st < 0) st += len;
        if (en < 0) en += len;
        if (st < 0) st = 0;
        if (en > len) en = len;
        if (en <= st) return alloc_str_bytes(nullptr, 0);
        const char* src = reinterpret_cast<const char*>(ptr) + st;
        return alloc_str_bytes(src, en - st);
    }
    inline int64_t gsl_bridge_str_chars(int64_t ptr) noexcept {
        int64_t len = ptr ? static_cast<int64_t>(reinterpret_cast<const uint64_t*>(ptr)[-1]) : 0;
        int64_t cap = std::max<int64_t>(8, len);
        int64_t* buf = new int64_t[static_cast<size_t>(cap)]();
        const uint64_t* chunks = reinterpret_cast<const uint64_t*>(ptr);
        for (int64_t i = 0; i < len; ++i) {
            buf[i] = static_cast<int64_t>((chunks[i >> 3] >> ((i & 7) * 8)) & 0xFFULL);
        }
        ListObj* lo = new ListObj{len, cap, buf};
        list_alloc().lists.push_back(lo);
        return reinterpret_cast<int64_t>(lo);
    }
    inline int64_t gsl_bridge_str8_chars(uint64_t d) noexcept {
        int64_t len = gsl_bridge_len_str8(d);
        int64_t cap = 8;
        int64_t* buf = new int64_t[8]();
        for (int64_t i = 0; i < len; ++i) buf[i] = static_cast<int64_t>((d >> (i * 8)) & 0xFFULL);
        ListObj* lo = new ListObj{len, cap, buf};
        list_alloc().lists.push_back(lo);
        return reinterpret_cast<int64_t>(lo);
    }
    inline int64_t gsl_bridge_i64_to_str(int64_t v) noexcept {
        char buf[32];
        auto [p, _] = std::to_chars(buf, buf + sizeof(buf), v);
        return alloc_str_bytes(buf, static_cast<int64_t>(p - buf));
    }
    inline int64_t gsl_bridge_f64_to_str(int64_t bits) noexcept {
        double v = std::bit_cast<double>(bits);
        char buf[48];
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
        auto [p, _] = std::to_chars(buf, buf + sizeof(buf), v);
        return alloc_str_bytes(buf, static_cast<int64_t>(p - buf));
#else
        int n = std::snprintf(buf, sizeof(buf), "%.15g", v);
        return alloc_str_bytes(buf, n > 0 ? static_cast<int64_t>(n) : 0);
#endif
    }
    inline int64_t gsl_bridge_str_to_i64(int64_t ptr) noexcept {
        if (!ptr) return 0;
        const char* p = reinterpret_cast<const char*>(ptr);
        int64_t len = static_cast<int64_t>(reinterpret_cast<const uint64_t*>(ptr)[-1]);
        int64_t v = 0;
        std::from_chars(p, p + len, v);
        return v;
    }
    inline int64_t gsl_bridge_str8_to_i64(uint64_t d) noexcept {
        int64_t len = gsl_bridge_len_str8(d);
        const char* p = reinterpret_cast<const char*>(&d);
        int64_t v = 0;
        std::from_chars(p, p + len, v);
        return v;
    }
    inline int64_t gsl_bridge_str_to_f64(int64_t ptr) noexcept {
        if (!ptr) return 0;
        const char* p = reinterpret_cast<const char*>(ptr);
        int64_t len = static_cast<int64_t>(reinterpret_cast<const uint64_t*>(ptr)[-1]);
        std::string tmp(p, static_cast<size_t>(len));
        return std::bit_cast<int64_t>(std::strtod(tmp.c_str(), nullptr));
    }
    inline int64_t gsl_bridge_str8_to_f64(uint64_t d) noexcept {
        char buf[9] = {};
        std::memcpy(buf, &d, 8);
        return std::bit_cast<int64_t>(std::strtod(buf, nullptr));
    }
    inline int64_t gsl_bridge_ord(uint64_t d, int64_t is_ptr) noexcept {
        if (!is_ptr) return static_cast<int64_t>(d & 0xFFULL);
        const uint64_t* p = reinterpret_cast<const uint64_t*>(d);
        return (p && p[-1] > 0) ? static_cast<int64_t>(p[0] & 0xFFULL) : 0;
    }
    inline int64_t gsl_bridge_chr(int64_t c) noexcept {
        return static_cast<int64_t>(static_cast<uint8_t>(c));
    }

    inline int64_t gsl_bridge_ipow(int64_t base, int64_t exp) noexcept {
        if (exp < 0) return 0;
        int64_t res = 1;
        while (exp > 0) {
            if (exp & 1) res *= base;
            exp >>= 1;
            if (exp > 0) base *= base;
        }
        return res;
    }
    inline int64_t gsl_bridge_pow_f64(int64_t a_bits, int64_t b_bits) noexcept {
        return std::bit_cast<int64_t>(std::pow(std::bit_cast<double>(a_bits), std::bit_cast<double>(b_bits)));
    }
    inline int64_t gsl_bridge_f64_round(int64_t bits) noexcept {
        return static_cast<int64_t>(std::llround(std::bit_cast<double>(bits)));
    }
    inline int64_t gsl_bridge_math_sin(int64_t b) noexcept { return std::bit_cast<int64_t>(std::sin(std::bit_cast<double>(b))); }
    inline int64_t gsl_bridge_math_cos(int64_t b) noexcept { return std::bit_cast<int64_t>(std::cos(std::bit_cast<double>(b))); }
    inline int64_t gsl_bridge_math_tan(int64_t b) noexcept { return std::bit_cast<int64_t>(std::tan(std::bit_cast<double>(b))); }
    inline int64_t gsl_bridge_math_asin(int64_t b) noexcept { return std::bit_cast<int64_t>(std::asin(std::bit_cast<double>(b))); }
    inline int64_t gsl_bridge_math_acos(int64_t b) noexcept { return std::bit_cast<int64_t>(std::acos(std::bit_cast<double>(b))); }
    inline int64_t gsl_bridge_math_atan(int64_t b) noexcept { return std::bit_cast<int64_t>(std::atan(std::bit_cast<double>(b))); }
    inline int64_t gsl_bridge_math_atan2(int64_t a, int64_t b) noexcept { return std::bit_cast<int64_t>(std::atan2(std::bit_cast<double>(a), std::bit_cast<double>(b))); }
    inline int64_t gsl_bridge_math_log(int64_t b) noexcept { return std::bit_cast<int64_t>(std::log(std::bit_cast<double>(b))); }
    inline int64_t gsl_bridge_math_log10(int64_t b) noexcept { return std::bit_cast<int64_t>(std::log10(std::bit_cast<double>(b))); }
    inline int64_t gsl_bridge_math_exp(int64_t b) noexcept { return std::bit_cast<int64_t>(std::exp(std::bit_cast<double>(b))); }
    inline int64_t gsl_bridge_math_floor(int64_t b) noexcept { return static_cast<int64_t>(std::floor(std::bit_cast<double>(b))); }
    inline int64_t gsl_bridge_math_ceil(int64_t b) noexcept { return static_cast<int64_t>(std::ceil(std::bit_cast<double>(b))); }
    inline int64_t gsl_bridge_math_fabs(int64_t b) noexcept { return std::bit_cast<int64_t>(std::fabs(std::bit_cast<double>(b))); }

    inline int64_t gsl_bridge_time_now() noexcept {
        double sec = static_cast<double>(now_ns()) / 1'000'000'000.0;
        return std::bit_cast<int64_t>(sec);
    }
    inline void gsl_bridge_time_sleep(int64_t sec_bits) noexcept {
        double sec = std::bit_cast<double>(sec_bits);
        if (sec > 0) std::this_thread::sleep_for(std::chrono::duration<double>(sec));
    }
    inline void gsl_bridge_rand_seed(int64_t s) noexcept {
        rng_state() = s ? static_cast<uint64_t>(s) : 0x9e3779b97f4a7c15ULL;
    }
    inline int64_t gsl_bridge_rand_f64() noexcept {
        double r = static_cast<double>(next_rand_u64() >> 11) * (1.0 / 9007199254740992.0);
        return std::bit_cast<int64_t>(r);
    }
    inline int64_t gsl_bridge_randint(int64_t a, int64_t b) noexcept {
        if (b <= a) return a;
        uint64_t span = static_cast<uint64_t>(b - a) + 1ULL;
        return a + static_cast<int64_t>(next_rand_u64() % span);
    }
    inline void gsl_bridge_sys_exit(int64_t code) noexcept {
        writer().flush();
        std::exit(static_cast<int>(code));
    }

    inline int64_t gsl_bridge_alloc_list(int64_t count, int64_t init_val) noexcept {
        if (count < 0) count = 0;
        int64_t cap = std::max<int64_t>(8, count);
        int64_t* buf = new int64_t[static_cast<size_t>(cap)]();
        for (int64_t i = 0; i < count; ++i) buf[i] = init_val;
        ListObj* lo = new ListObj{count, cap, buf};
        list_alloc().lists.push_back(lo);
        return reinterpret_cast<int64_t>(lo);
    }
    inline int64_t gsl_bridge_list_append(int64_t ptr, int64_t val) noexcept {
        auto* lo = reinterpret_cast<ListObj*>(ptr);
        if (!lo) return 0;
        if (lo->len >= lo->cap) {
            int64_t new_cap = std::max<int64_t>(8, lo->cap * 2);
            int64_t* nb = new int64_t[static_cast<size_t>(new_cap)];
            if (lo->len > 0) std::memcpy(nb, lo->data, static_cast<size_t>(lo->len) * sizeof(int64_t));
            delete[] lo->data;
            lo->data = nb;
            lo->cap = new_cap;
        }
        lo->data[lo->len++] = val;
        return 0;
    }
    inline int64_t gsl_bridge_list_pop(int64_t ptr, int64_t idx) noexcept {
        auto* lo = reinterpret_cast<ListObj*>(ptr);
        if (!lo || lo->len <= 0) {
            emit_warning("[Geemeth Warning] IndexError: pop from empty list");
            return 0;
        }
        if (idx < 0) idx += lo->len;
        if (idx < 0 || idx >= lo->len) {
            emit_warning("[Geemeth Warning] IndexError: pop index out of range");
            return 0;
        }
        int64_t val = lo->data[idx];
        for (int64_t i = idx; i + 1 < lo->len; ++i) lo->data[i] = lo->data[i + 1];
        --lo->len;
        return val;
    }
    inline int64_t gsl_bridge_list_clear(int64_t ptr) noexcept {
        auto* lo = reinterpret_cast<ListObj*>(ptr);
        if (lo) lo->len = 0;
        return 0;
    }
    inline int64_t gsl_bridge_list_reverse(int64_t ptr) noexcept {
        auto* lo = reinterpret_cast<ListObj*>(ptr);
        if (lo && lo->len > 1) std::reverse(lo->data, lo->data + lo->len);
        return 0;
    }
    inline int64_t gsl_bridge_list_extend(int64_t ptr, int64_t other_ptr) noexcept {
        auto* lo = reinterpret_cast<ListObj*>(ptr);
        auto* ot = reinterpret_cast<ListObj*>(other_ptr);
        if (!lo || !ot) return 0;
        for (int64_t i = 0; i < ot->len; ++i) gsl_bridge_list_append(ptr, ot->data[i]);
        return 0;
    }
    inline int64_t gsl_bridge_list_insert(int64_t ptr, int64_t idx, int64_t val) noexcept {
        auto* lo = reinterpret_cast<ListObj*>(ptr);
        if (!lo) return 0;
        if (idx < 0) idx += lo->len;
        idx = std::clamp<int64_t>(idx, 0, lo->len);
        gsl_bridge_list_append(ptr, 0);
        for (int64_t i = lo->len - 1; i > idx; --i) lo->data[i] = lo->data[i - 1];
        lo->data[idx] = val;
        return 0;
    }
    inline int64_t gsl_bridge_list_count(int64_t ptr, int64_t val) noexcept {
        auto* lo = reinterpret_cast<ListObj*>(ptr);
        if (!lo) return 0;
        int64_t c = 0;
        for (int64_t i = 0; i < lo->len; ++i) if (lo->data[i] == val) ++c;
        return c;
    }
    inline int64_t gsl_bridge_list_index(int64_t ptr, int64_t val) noexcept {
        auto* lo = reinterpret_cast<ListObj*>(ptr);
        if (!lo) return -1;
        for (int64_t i = 0; i < lo->len; ++i) if (lo->data[i] == val) return i;
        emit_warning("[Geemeth Warning] ValueError: value is not in list");
        return -1;
    }
    inline int64_t gsl_bridge_list_slice(int64_t ptr, int64_t st, int64_t en) noexcept {
        auto* lo = reinterpret_cast<ListObj*>(ptr);
        int64_t len = lo ? lo->len : 0;
        if (st < 0) st += len;
        if (en < 0) en += len;
        if (st < 0) st = 0;
        if (en > len) en = len;
        int64_t n = (en > st) ? (en - st) : 0;
        int64_t cap = std::max<int64_t>(8, n);
        int64_t* buf = new int64_t[static_cast<size_t>(cap)]();
        if (n > 0) std::memcpy(buf, lo->data + st, static_cast<size_t>(n) * sizeof(int64_t));
        ListObj* out = new ListObj{n, cap, buf};
        list_alloc().lists.push_back(out);
        return reinterpret_cast<int64_t>(out);
    }
    inline int64_t gsl_bridge_list_has(int64_t ptr, int64_t val) noexcept {
        auto* lo = reinterpret_cast<ListObj*>(ptr);
        if (!lo) return 0;
        for (int64_t i = 0; i < lo->len; ++i) if (lo->data[i] == val) return 1;
        return 0;
    }
    inline int64_t gsl_bridge_list_sum(int64_t ptr) noexcept {
        auto* lo = reinterpret_cast<ListObj*>(ptr);
        int64_t s = 0;
        if (lo) for (int64_t i = 0; i < lo->len; ++i) s += lo->data[i];
        return s;
    }
    inline int64_t gsl_bridge_list_min(int64_t ptr) noexcept {
        auto* lo = reinterpret_cast<ListObj*>(ptr);
        if (!lo || lo->len <= 0) return 0;
        int64_t m = lo->data[0];
        for (int64_t i = 1; i < lo->len; ++i) if (lo->data[i] < m) m = lo->data[i];
        return m;
    }
    inline int64_t gsl_bridge_list_max(int64_t ptr) noexcept {
        auto* lo = reinterpret_cast<ListObj*>(ptr);
        if (!lo || lo->len <= 0) return 0;
        int64_t m = lo->data[0];
        for (int64_t i = 1; i < lo->len; ++i) if (lo->data[i] > m) m = lo->data[i];
        return m;
    }

    inline int64_t gsl_bridge_arr_oob_get(int64_t ptr, int64_t idx) noexcept {
        auto* lo = reinterpret_cast<ListObj*>(ptr);
        if (!lo) return 0;
        if (idx < 0 && idx + lo->len >= 0) return lo->data[idx + lo->len];
        char buf[96];
        std::snprintf(buf, sizeof(buf), "[Geemeth Warning] IndexError: list index %lld out of bounds (len=%lld)",
                      static_cast<long long>(idx), static_cast<long long>(lo->len));
        emit_warning(buf);
        return 0;
    }
    inline void gsl_bridge_arr_oob_set(int64_t ptr, int64_t idx, int64_t val) noexcept {
        auto* lo = reinterpret_cast<ListObj*>(ptr);
        if (!lo) return;
        if (idx < 0 && idx + lo->len >= 0) { lo->data[idx + lo->len] = val; return; }
        char buf[96];
        std::snprintf(buf, sizeof(buf), "[Geemeth Warning] IndexError: list assignment index %lld out of bounds (len=%lld)",
                      static_cast<long long>(idx), static_cast<long long>(lo->len));
        emit_warning(buf);
    }

    inline int64_t gsl_bridge_alloc_obj(int64_t total_slots) noexcept {
        if (total_slots < 1) total_slots = 1;
        int64_t* mem = new int64_t[static_cast<size_t>(total_slots)]();
        obj_alloc().objs.push_back(mem);
        return reinterpret_cast<int64_t>(mem);
    }
    inline int64_t gsl_bridge_obj_get_dyn(int64_t obj_ptr, int64_t attr_id) noexcept {
        if (!obj_ptr) return 0;
        int64_t* mem = reinterpret_cast<int64_t*>(obj_ptr);
        auto* m = reinterpret_cast<FlatMap*>(mem[0]);
        if (!m) return 0;
        uint64_t out = 0;
        if (!m->try_get(static_cast<uint64_t>(attr_id), out)) return 0;
        return static_cast<int64_t>(out);
    }
    inline int64_t gsl_bridge_obj_set_dyn(int64_t obj_ptr, int64_t attr_id, int64_t val) noexcept {
        if (!obj_ptr) return val;
        int64_t* mem = reinterpret_cast<int64_t*>(obj_ptr);
        auto* m = reinterpret_cast<FlatMap*>(mem[0]);
        if (!m) {
            m = new FlatMap(false);
            dict_alloc().maps.push_back(m);
            mem[0] = reinterpret_cast<int64_t>(m);
        }
        m->set(static_cast<uint64_t>(attr_id), static_cast<uint64_t>(val));
        return val;
    }

    inline int64_t gsl_bridge_dict_alloc(int64_t str_keys) noexcept {
        auto* m = new FlatMap(str_keys != 0);
        dict_alloc().maps.push_back(m);
        return reinterpret_cast<int64_t>(m);
    }
    inline int64_t gsl_bridge_dict_get(int64_t d, int64_t k) noexcept {
        auto* m = reinterpret_cast<FlatMap*>(d);
        uint64_t out = 0;
        if (!m->try_get(static_cast<uint64_t>(k), out)) {
            emit_warning("[Geemeth Warning] KeyError: key not found in dict");
            return 0;
        }
        return static_cast<int64_t>(out);
    }
    inline int64_t gsl_bridge_dict_get_def(int64_t d, int64_t k, int64_t def) noexcept {
        auto* m = reinterpret_cast<FlatMap*>(d);
        uint64_t out = 0;
        return m->try_get(static_cast<uint64_t>(k), out) ? static_cast<int64_t>(out) : def;
    }
    inline int64_t gsl_bridge_dict_set(int64_t d, int64_t k, int64_t v) noexcept {
        auto* m = reinterpret_cast<FlatMap*>(d);
        m->set(static_cast<uint64_t>(k), static_cast<uint64_t>(v));
        return v;
    }
    inline int64_t gsl_bridge_dict_has(int64_t d, int64_t k) noexcept {
        auto* m = reinterpret_cast<FlatMap*>(d);
        uint64_t out = 0;
        return m->try_get(static_cast<uint64_t>(k), out) ? 1 : 0;
    }
    inline int64_t gsl_bridge_dict_len(int64_t d) noexcept {
        return reinterpret_cast<FlatMap*>(d)->size();
    }
    inline int64_t gsl_bridge_dict_keys(int64_t d) noexcept {
        return reinterpret_cast<FlatMap*>(d)->to_key_list();
    }
    inline int64_t gsl_bridge_dict_pop(int64_t d, int64_t k) noexcept {
        auto* m = reinterpret_cast<FlatMap*>(d);
        uint64_t out = 0;
        if (!m->erase(static_cast<uint64_t>(k), out)) {
            emit_warning("[Geemeth Warning] KeyError: pop key not found in dict");
            return 0;
        }
        return static_cast<int64_t>(out);
    }
}

} // namespace Geemeth