#pragma once
#include <bit>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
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

    inline void write_str(const char* s) noexcept {
        if (!s) return;
        while (*s) put_char(*s++);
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

struct ListAllocator {
    std::vector<int64_t*> chunks;
    ~ListAllocator() { for (int64_t* p : chunks) delete[] p; }
};
inline ListAllocator& list_alloc() noexcept {
    thread_local ListAllocator inst;
    return inst;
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
    inline void gsl_bridge_print_i64(int64_t v) noexcept { writer().write_i64(v); }
    inline void gsl_bridge_print_f64(int64_t bits) noexcept { writer().write_f64(std::bit_cast<double>(bits)); }
    inline void gsl_bridge_print_str(const char* s) noexcept { writer().write_str(s); }
    inline void gsl_bridge_print_str8(uint64_t d) noexcept { writer().write_str8(d); }
    inline void gsl_bridge_print_sp() noexcept { writer().put_char(' '); }
    inline void gsl_bridge_print_nl() noexcept { writer().put_nl(); writer().flush(); }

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
    inline int64_t gsl_bridge_pow_f64(int64_t a_bits, int64_t b_bits) noexcept {
        double r = std::pow(std::bit_cast<double>(a_bits), std::bit_cast<double>(b_bits));
        return std::bit_cast<int64_t>(r);
    }
    inline int64_t gsl_bridge_alloc_list(int64_t count, int64_t init_val) noexcept {
        if (count < 0) count = 0;
        int64_t* raw = new int64_t[static_cast<size_t>(count) + 1];
        raw[0] = count;
        for (int64_t i = 0; i < count; ++i) raw[i + 1] = init_val;
        list_alloc().chunks.push_back(raw);
        return reinterpret_cast<int64_t>(raw + 1);
    }
}

} // namespace Geemeth