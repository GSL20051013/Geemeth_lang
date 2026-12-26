#pragma once
#include <bit>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#endif
#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#elif defined(_WIN32)
#include <io.h>
#endif

#if defined(__GNUC__) || defined(__clang__)
#define GSL_INLINE      __attribute__((always_inline)) inline
#define GSL_NOINLINE    __attribute__((noinline))
#define GSL_LIKELY(x)   __builtin_expect(!!(x), 1)
#define GSL_UNLIKELY(x) __builtin_expect(!!(x), 0)
#else
#define GSL_INLINE      inline
#define GSL_NOINLINE
#define GSL_LIKELY(x)   (x)
#define GSL_UNLIKELY(x) (x)
#endif

namespace Geemeth {

enum FieldKind : uint8_t { FLD_WORD = 0, FLD_BIT = 1, FLD_PBIT_ARR = 2, FLD_ARR = 3 };
enum ValType   : uint8_t {
    TY_INT = 0, TY_FLOAT = 1, TY_STR8 = 2, TY_STR = 3,
    TY_LIST = 4, TY_DICT = 5, TY_BOOL = 6, TY_NONE = 7,
    TY_SET = 8, TY_FILE = 9, TY_RE_MATCH = 10, TY_FN = 11
};
enum ExcCode : int64_t {
    EXC_NONE = 0, EXC_EXCEPTION = 1, EXC_VALUE = 2, EXC_KEY = 3,
    EXC_INDEX = 4, EXC_TYPE = 5, EXC_ZERO_DIV = 6, EXC_IMPORT = 7,
    EXC_ATTR = 8, EXC_FILE = 9, EXC_RUNTIME = 10, EXC_ASSERT = 11
};

struct ListObj {
    int64_t  len;
    int64_t  cap;
    int64_t* data;
    uint8_t  elem_type{TY_INT};
    uint8_t  is_tuple{0};
};

inline int      g_cli_argc = 0;
inline char**   g_cli_argv = nullptr;
inline uint64_t g_compute_start_ns = 0;

struct ExcState { int64_t code{0}; char msg[256]{}; };
inline ExcState& exc_state() noexcept { thread_local ExcState e; return e; }

GSL_INLINE void cpu_pause() noexcept {
#if defined(__x86_64__) || defined(_M_X64)
    _mm_pause();
#elif defined(__aarch64__)
    asm volatile("yield" ::: "memory");
#else
    std::this_thread::yield();
#endif
}

inline uint64_t now_ns() noexcept {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

GSL_INLINE size_t str8_len(uint64_t d) noexcept {
    uint64_t z = (d - 0x0101010101010101ULL) & ~d & 0x8080808080808080ULL;
    return z ? static_cast<size_t>(std::countr_zero(z) >> 3) : 8;
}

class FastWriter {
    static constexpr size_t BUF_SIZE = 1 << 16;
    char buf[BUF_SIZE];
public:
    size_t pos = 0;
    ~FastWriter() { flush(); }

    GSL_INLINE void flush() noexcept {
        if (pos > 0) {
#if defined(__unix__) || defined(__APPLE__)
            [[maybe_unused]] auto _ = ::write(STDOUT_FILENO, buf, pos);
#elif defined(_WIN32)
            ::_write(1, buf, static_cast<unsigned int>(pos));
#endif
            pos = 0;
        }
    }
    GSL_INLINE void ensure(size_t n) noexcept { if (GSL_UNLIKELY(pos + n > BUF_SIZE)) flush(); }
    GSL_INLINE void put_char(char c) noexcept { ensure(1); buf[pos++] = c; }
    GSL_INLINE void put_nl() noexcept { ensure(1); buf[pos++] = '\n'; }

    inline void write_bytes(const char* p, size_t n) noexcept {
        while (n > 0) {
            size_t chunk = (n < BUF_SIZE - pos) ? n : (BUF_SIZE - pos);
            if (!chunk) { flush(); chunk = (n < BUF_SIZE) ? n : BUF_SIZE; }
            std::memcpy(buf + pos, p, chunk);
            pos += chunk; p += chunk; n -= chunk;
        }
    }
    GSL_INLINE void write_str(const char* s) noexcept { if (s) write_bytes(s, std::strlen(s)); }
    GSL_INLINE void write_str8(uint64_t d) noexcept {
        size_t len = str8_len(d); ensure(8); std::memcpy(buf + pos, &d, 8); pos += len;
    }
    GSL_INLINE void write_i64(int64_t v) noexcept {
        ensure(24); pos = static_cast<size_t>(std::to_chars(buf + pos, buf + BUF_SIZE, v).ptr - buf);
    }
    GSL_INLINE void write_f64(double v) noexcept {
        ensure(32);
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
        pos = static_cast<size_t>(std::to_chars(buf + pos, buf + BUF_SIZE, v).ptr - buf);
#else
        int n = std::snprintf(buf + pos, BUF_SIZE - pos, "%.15g", v);
        if (n > 0) pos += static_cast<size_t>(n);
#endif
    }
};

inline FastWriter& writer() noexcept { static FastWriter w; return w; }
inline std::mutex& warn_mutex() noexcept { static std::mutex m; return m; }

inline void emit_warning(const char* msg) noexcept {
    std::lock_guard<std::mutex> lk(warn_mutex());
    writer().flush();
    std::fprintf(stderr, "%s\n", msg);
    std::fflush(stderr);
}

struct WriterSink {
    GSL_INLINE void put_char(char c) noexcept { writer().put_char(c); }
    GSL_INLINE void write_str(const char* s) noexcept { writer().write_str(s); }
    GSL_INLINE void write_bytes(const char* p, size_t n) noexcept { writer().write_bytes(p, n); }
    GSL_INLINE void write_str8(uint64_t d) noexcept { writer().write_str8(d); }
    GSL_INLINE void write_i64(int64_t v) noexcept { writer().write_i64(v); }
    GSL_INLINE void write_f64(double v) noexcept { writer().write_f64(v); }
};

struct StrSink {
    std::string out;
    GSL_INLINE void put_char(char c) { out.push_back(c); }
    GSL_INLINE void write_str(const char* s) { if (s) out.append(s); }
    GSL_INLINE void write_bytes(const char* p, size_t n) { if (n) out.append(p, n); }
    GSL_INLINE void write_str8(uint64_t d) { out.append(reinterpret_cast<const char*>(&d), str8_len(d)); }
    GSL_INLINE void write_i64(int64_t v) { char b[24]; auto [p,_] = std::to_chars(b, b+24, v); out.append(b, p); }
    GSL_INLINE void write_f64(double v) {
        char b[48];
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
        auto [p,_] = std::to_chars(b, b+48, v); out.append(b, p);
#else
        int n = std::snprintf(b, 48, "%.15g", v); if (n > 0) out.append(b, static_cast<size_t>(n));
#endif
    }
};

class FastReader {
    static constexpr size_t BUF_SIZE = 1 << 16;
    char buf[BUF_SIZE];
    size_t pos = 0, len = 0;

    bool refill() noexcept {
        writer().flush(); pos = 0;
#if defined(__unix__) || defined(__APPLE__)
        ssize_t n = ::read(STDIN_FILENO, buf, BUF_SIZE); len = (n > 0) ? static_cast<size_t>(n) : 0;
#elif defined(_WIN32)
        int n = ::_read(0, buf, static_cast<unsigned int>(BUF_SIZE)); len = (n > 0) ? static_cast<size_t>(n) : 0;
#endif
        return len > 0;
    }
    GSL_INLINE int next_char() noexcept {
        if (GSL_UNLIKELY(pos >= len && !refill())) return -1;
        return static_cast<unsigned char>(buf[pos++]);
    }
public:
    inline int64_t read_int64() noexcept {
        int c = next_char(); while (c != -1 && static_cast<unsigned>(c) <= ' ') c = next_char();
        bool neg = (c == '-'); if (neg) c = next_char();
        uint64_t v = 0; while (static_cast<unsigned>(c - '0') < 10u) { v = v * 10 + static_cast<uint64_t>(c - '0'); c = next_char(); }
        return neg ? -static_cast<int64_t>(v) : static_cast<int64_t>(v);
    }
    inline double read_f64() noexcept {
        char tmp[64]; size_t i = 0; int c = next_char();
        while (c != -1 && static_cast<unsigned>(c) <= ' ') c = next_char();
        while (c != -1 && static_cast<unsigned>(c) > ' ' && i < 63) { tmp[i++] = static_cast<char>(c); c = next_char(); }
        tmp[i] = '\0'; return std::strtod(tmp, nullptr);
    }
    inline std::string read_line() noexcept {
        std::string out; int c = next_char();
        while (c != -1 && c != '\n') { if (c != '\r') out.push_back(static_cast<char>(c)); c = next_char(); }
        return out;
    }
};

inline FastReader& reader() noexcept { static FastReader r; return r; }

struct FileReader {
    static bool read_all(const char* path, std::string& out) noexcept {
        std::FILE* f = std::fopen(path, "rb"); if (!f) return false;
        std::fseek(f, 0, SEEK_END); long sz = std::ftell(f); std::fseek(f, 0, SEEK_SET);
        if (sz < 0) { std::fclose(f); return false; }
        out.resize(static_cast<size_t>(sz));
        if (sz > 0) out.resize(std::fread(out.data(), 1, static_cast<size_t>(sz), f));
        std::fclose(f); return true;
    }
    static std::string extract_dir(std::string_view p) noexcept {
        size_t i = p.find_last_of("/\\");
        return (i == std::string_view::npos) ? std::string(".") : std::string(p.substr(0, i));
    }
};

extern "C" {
inline int64_t gsl_bridge_div0() noexcept {
    exc_state().code = EXC_ZERO_DIV;
    std::snprintf(exc_state().msg, sizeof(exc_state().msg), "division or modulo by zero");
    emit_warning("[Geemeth Warning] ZeroDivisionError: division or modulo by zero (returning 0)");
    return 0;
}
inline int64_t gsl_bridge_exc_check() noexcept { return exc_state().code; }
inline void    gsl_bridge_exc_clear() noexcept { exc_state().code = EXC_NONE; exc_state().msg[0] = '\0'; }
inline int64_t gsl_bridge_exc_raise(int64_t code, int64_t msg_ptr) noexcept {
    exc_state().code = code ? code : EXC_EXCEPTION;
    if (msg_ptr) {
        const uint64_t* p = reinterpret_cast<const uint64_t*>(msg_ptr);
        size_t n = std::min<size_t>(static_cast<size_t>(p[-1]), sizeof(exc_state().msg) - 1);
        std::memcpy(exc_state().msg, p, n); exc_state().msg[n] = '\0';
    } else exc_state().msg[0] = '\0';
    return exc_state().code;
}
} // extern "C"

} // namespace Geemeth