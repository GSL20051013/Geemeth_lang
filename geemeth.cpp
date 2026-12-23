#include <atomic>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#endif

#if defined(__unix__) || defined(__APPLE__)
#include <sys/mman.h>
#include <unistd.h>
#include <pthread.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#endif

#ifndef MAP_FAILED
#define MAP_FAILED ((void*)(intptr_t)-1)
#endif

namespace Geemeth {

// ============================================================================
// 1. FAST I/O & TIMING
// ============================================================================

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
    inline void write_i64(int64_t val) noexcept {
        ensure(24);
        auto [p, _] = std::to_chars(buf + pos, buf + BUF_SIZE, val);
        pos = static_cast<size_t>(p - buf);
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

extern "C" {
    inline int64_t gsl_bridge_input() noexcept {
        int64_t v = reader().read_int64();
        g_compute_start_ns = now_ns();
        return v;
    }
    inline void gsl_bridge_print_i64(int64_t v) noexcept { writer().write_i64(v); }
    inline void gsl_bridge_print_str(const char* s) noexcept { writer().write_str(s); }
    inline void gsl_bridge_print_sp() noexcept { writer().put_char(' '); }
    inline void gsl_bridge_print_nl() noexcept { writer().put_nl(); writer().flush(); }
}

// ============================================================================
// 2. PRE-COMPILED x86-64 REGISTER-PINNED STENCILS
// ============================================================================

enum PatchKind : uint8_t {
    PATCH_NONE = 0,
    PATCH_REX_R,
    PATCH_REX_B,
    PATCH_MODRM_REG,
    PATCH_MODRM_RM,
    PATCH_OP_ADD_REG,
    PATCH_IMM8,
    PATCH_IMM32,
    PATCH_IMM64,
    PATCH_DISP32_CTX,
    PATCH_REL32_JMP
};

struct PatchReloc {
    uint8_t   code_offset;
    PatchKind kind;
    uint8_t   operand_idx;
};

struct StencilEntry {
    const uint8_t* bytes;
    uint8_t        length;
    uint8_t        reloc_count;
    PatchReloc     relocs[12];
};

#if defined(_WIN32)
static const uint8_t S_PROLOGUE[] = {
    0x53, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57,
    0x48, 0x83, 0xEC, 0x28,
    0x48, 0x89, 0xCB
};
static const uint8_t S_EPILOGUE[] = {
    0x48, 0x83, 0xC4, 0x28,
    0x41, 0x5F, 0x41, 0x5E, 0x41, 0x5D, 0x41, 0x5C, 0x5D, 0x5B,
    0xC3
};
#else
static const uint8_t S_PROLOGUE[] = {
    0x53, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57,
    0x48, 0x83, 0xEC, 0x08,
    0x48, 0x89, 0xFB
};
static const uint8_t S_EPILOGUE[] = {
    0x48, 0x83, 0xC4, 0x08,
    0x41, 0x5F, 0x41, 0x5E, 0x41, 0x5D, 0x41, 0x5C, 0x5D, 0x5B,
    0xC3
};
#endif

static const uint8_t S_LOAD_IMM_R[] = { 0x48, 0xB8, 0,0,0,0,0,0,0,0 };
static const uint8_t S_MOV_RR[]     = { 0x48, 0x89, 0xC0 };
static const uint8_t S_ADD_RR[]     = { 0x48, 0x01, 0xC0 };
static const uint8_t S_SUB_RR[]     = { 0x48, 0x29, 0xC0 };
static const uint8_t S_ADD_RI8[]    = { 0x48, 0x83, 0xC0, 0 };
static const uint8_t S_ADD_RI32[]   = { 0x48, 0x81, 0xC0, 0,0,0,0 };
static const uint8_t S_MUL_RR[]     = { 0x48, 0x0F, 0xAF, 0xC0 };
static const uint8_t S_NEG_R[]      = { 0x48, 0x89, 0xC0, 0x48, 0xF7, 0xD8 };

// 32-bit unsigned div fast-path + 64-bit signed idiv fallback
static const uint8_t S_DIV_RR[] = {
    0x48, 0x89, 0xC0,       // 0:  mov rax, r_a
    0x48, 0x89, 0xC2,       // 3:  mov rdx, rax
    0x48, 0x09, 0xC2,       // 6:  or rdx, r_b
    0x48, 0xC1, 0xEA, 0x20, // 9:  shr rdx, 32
    0x75, 0x07,             // 13: jnz +7 (to 22)
    0x31, 0xD2,             // 15: xor edx, edx
    0x40, 0xF7, 0xF0,       // 17: div r32_b
    0xEB, 0x05,             // 20: jmp +5 (to 27)
    0x48, 0x99,             // 22: cqo
    0x48, 0xF7, 0xF8,       // 24: idiv r64_b
    0x48, 0x89, 0xC0        // 27: mov r_dst, rax
};

static const uint8_t S_MOD_RR[] = {
    0x48, 0x89, 0xC0,
    0x48, 0x89, 0xC2,
    0x48, 0x09, 0xC2,
    0x48, 0xC1, 0xEA, 0x20,
    0x75, 0x07,
    0x31, 0xD2,
    0x40, 0xF7, 0xF0,
    0xEB, 0x05,
    0x48, 0x99,
    0x48, 0xF7, 0xF8,
    0x48, 0x89, 0xD0        // 27: mov r_dst, rdx
};

static const uint8_t S_LOAD_MEM[]  = { 0x48, 0x8B, 0x83, 0,0,0,0 };
static const uint8_t S_STORE_MEM[] = { 0x48, 0x89, 0x83, 0,0,0,0 };

#define DEFINE_CMP_JCC(name, cc) \
static const uint8_t name[] = { 0x48, 0x39, 0xC0, 0x0F, cc, 0,0,0,0 }

DEFINE_CMP_JCC(S_CMP_JE,  0x84);
DEFINE_CMP_JCC(S_CMP_JNE, 0x85);
DEFINE_CMP_JCC(S_CMP_JL,  0x8C);
DEFINE_CMP_JCC(S_CMP_JLE, 0x8E);
DEFINE_CMP_JCC(S_CMP_JG,  0x8F);
DEFINE_CMP_JCC(S_CMP_JGE, 0x8D);

static const uint8_t S_TEST_JZ[]  = { 0x48, 0x85, 0xC0, 0x0F, 0x84, 0,0,0,0 };
static const uint8_t S_TEST_JNZ[] = { 0x48, 0x85, 0xC0, 0x0F, 0x85, 0,0,0,0 };

#define DEFINE_CMP_SET(name, cc) \
static const uint8_t name[] = { 0x48, 0x39, 0xC0, 0x0F, cc, 0xC0, 0x48, 0x0F, 0xB6, 0xC0 }

DEFINE_CMP_SET(S_SET_EQ, 0x94);
DEFINE_CMP_SET(S_SET_NE, 0x95);
DEFINE_CMP_SET(S_SET_LT, 0x9C);
DEFINE_CMP_SET(S_SET_LE, 0x9E);
DEFINE_CMP_SET(S_SET_GT, 0x9F);
DEFINE_CMP_SET(S_SET_GE, 0x9D);

static const uint8_t S_NOT_R[] = { 0x48, 0x85, 0xC0, 0x0F, 0x94, 0xC0, 0x48, 0x0F, 0xB6, 0xC0 };
static const uint8_t S_JMP[]   = { 0xE9, 0,0,0,0 };

static const uint8_t S_INPUT_I64[] = {
    0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0xB8, 0,0,0,0,0,0,0,0,
    0xFF, 0xD0,
    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58,
    0x48, 0x89, 0xC0
};

#if defined(_WIN32)
static const uint8_t S_PRINT_I64[] = {
    0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0x89, 0xC1,
    0x48, 0xB8, 0,0,0,0,0,0,0,0,
    0xFF, 0xD0,
    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58
};
static const uint8_t S_PRINT_STR[] = {
    0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0xB9, 0,0,0,0,0,0,0,0,
    0x48, 0xB8, 0,0,0,0,0,0,0,0,
    0xFF, 0xD0,
    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58
};
static const uint8_t S_CALL[] = {
    0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0x8D, 0x8B, 0,0,0,0,
    0x48, 0xB8, 0,0,0,0,0,0,0,0,
    0x48, 0x8B, 0x00,
    0xFF, 0xD0,
    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58,
    0x48, 0x89, 0xC0
};
#else
static const uint8_t S_PRINT_I64[] = {
    0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0x89, 0xC7,
    0x48, 0xB8, 0,0,0,0,0,0,0,0,
    0xFF, 0xD0,
    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58
};
static const uint8_t S_PRINT_STR[] = {
    0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0xBF, 0,0,0,0,0,0,0,0,
    0x48, 0xB8, 0,0,0,0,0,0,0,0,
    0xFF, 0xD0,
    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58
};
static const uint8_t S_CALL[] = {
    0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0x8D, 0xBB, 0,0,0,0,
    0x48, 0xB8, 0,0,0,0,0,0,0,0,
    0x48, 0x8B, 0x00,
    0xFF, 0xD0,
    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58,
    0x48, 0x89, 0xC0
};
#endif

static const uint8_t S_CALL_VOID[] = {
    0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0xB8, 0,0,0,0,0,0,0,0,
    0xFF, 0xD0,
    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58
};

static const uint8_t S_RET_VAL[] = {
    0x48, 0x89, 0xC0,
#if defined(_WIN32)
    0x48, 0x83, 0xC4, 0x28, 0x41, 0x5F, 0x41, 0x5E, 0x41, 0x5D, 0x41, 0x5C, 0x5D, 0x5B, 0xC3
#else
    0x48, 0x83, 0xC4, 0x08, 0x41, 0x5F, 0x41, 0x5E, 0x41, 0x5D, 0x41, 0x5C, 0x5D, 0x5B, 0xC3
#endif
};

static const uint8_t S_RET_VOID[] = {
    0x31, 0xC0,
#if defined(_WIN32)
    0x48, 0x83, 0xC4, 0x28, 0x41, 0x5F, 0x41, 0x5E, 0x41, 0x5D, 0x41, 0x5C, 0x5D, 0x5B, 0xC3
#else
    0x48, 0x83, 0xC4, 0x08, 0x41, 0x5F, 0x41, 0x5E, 0x41, 0x5D, 0x41, 0x5C, 0x5D, 0x5B, 0xC3
#endif
};

enum Opcode : uint8_t {
    OP_NONE = 0,
    OP_LOAD_IMM_R,
    OP_MOV_RR,
    OP_ADD_RR,
    OP_SUB_RR,
    OP_ADD_RI8,
    OP_ADD_RI32,
    OP_MUL_RR,
    OP_DIV_RR,
    OP_MOD_RR,
    OP_NEG_R,
    OP_LOAD_MEM,
    OP_STORE_MEM,
    OP_CMP_JE,
    OP_CMP_JNE,
    OP_CMP_JL,
    OP_CMP_JLE,
    OP_CMP_JG,
    OP_CMP_JGE,
    OP_TEST_JZ,
    OP_TEST_JNZ,
    OP_SET_EQ,
    OP_SET_NE,
    OP_SET_LT,
    OP_SET_LE,
    OP_SET_GT,
    OP_SET_GE,
    OP_NOT_R,
    OP_JMP,
    OP_INPUT_I64,
    OP_PRINT_I64,
    OP_PRINT_STR,
    OP_CALL_VOID,
    OP_CALL,
    OP_RET_VAL,
    OP_RET_VOID
};

inline const StencilEntry STENCIL_TABLE[256] = {
    {},
    { S_LOAD_IMM_R, sizeof(S_LOAD_IMM_R), 3, { {0, PATCH_REX_B, 0}, {1, PATCH_OP_ADD_REG, 0}, {2, PATCH_IMM64, 1} } },
    { S_MOV_RR,     sizeof(S_MOV_RR),     4, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1} } },
    { S_ADD_RR,     sizeof(S_ADD_RR),     4, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1} } },
    { S_SUB_RR,     sizeof(S_SUB_RR),     4, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1} } },
    { S_ADD_RI8,    sizeof(S_ADD_RI8),    3, { {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_RM, 0}, {3, PATCH_IMM8, 1} } },
    { S_ADD_RI32,   sizeof(S_ADD_RI32),   3, { {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_RM, 0}, {3, PATCH_IMM32, 1} } },
    { S_MUL_RR,     sizeof(S_MUL_RR),     4, { {0, PATCH_REX_R, 0}, {0, PATCH_REX_B, 1}, {3, PATCH_MODRM_REG, 0}, {3, PATCH_MODRM_RM, 1} } },
    { S_DIV_RR,     sizeof(S_DIV_RR),    10, { {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_REG, 1}, {6, PATCH_REX_R, 2}, {8, PATCH_MODRM_REG, 2}, {17, PATCH_REX_B, 2}, {19, PATCH_MODRM_RM, 2}, {24, PATCH_REX_B, 2}, {26, PATCH_MODRM_RM, 2}, {27, PATCH_REX_B, 0}, {29, PATCH_MODRM_RM, 0} } },
    { S_MOD_RR,     sizeof(S_MOD_RR),    10, { {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_REG, 1}, {6, PATCH_REX_R, 2}, {8, PATCH_MODRM_REG, 2}, {17, PATCH_REX_B, 2}, {19, PATCH_MODRM_RM, 2}, {24, PATCH_REX_B, 2}, {26, PATCH_MODRM_RM, 2}, {27, PATCH_REX_B, 0}, {29, PATCH_MODRM_RM, 0} } },
    { S_NEG_R,      sizeof(S_NEG_R),      6, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1}, {3, PATCH_REX_B, 0}, {5, PATCH_MODRM_RM, 0} } },
    { S_LOAD_MEM,   sizeof(S_LOAD_MEM),   3, { {0, PATCH_REX_R, 0}, {2, PATCH_MODRM_REG, 0}, {3, PATCH_DISP32_CTX, 1} } },
    { S_STORE_MEM,  sizeof(S_STORE_MEM),  3, { {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_REG, 1}, {3, PATCH_DISP32_CTX, 0} } },
    { S_CMP_JE,     sizeof(S_CMP_JE),     5, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1}, {5, PATCH_REL32_JMP, 2} } },
    { S_CMP_JNE,    sizeof(S_CMP_JNE),    5, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1}, {5, PATCH_REL32_JMP, 2} } },
    { S_CMP_JL,     sizeof(S_CMP_JL),     5, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1}, {5, PATCH_REL32_JMP, 2} } },
    { S_CMP_JLE,    sizeof(S_CMP_JLE),    5, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1}, {5, PATCH_REL32_JMP, 2} } },
    { S_CMP_JG,     sizeof(S_CMP_JG),     5, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1}, {5, PATCH_REL32_JMP, 2} } },
    { S_CMP_JGE,    sizeof(S_CMP_JGE),    5, { {0, PATCH_REX_B, 0}, {0, PATCH_REX_R, 1}, {2, PATCH_MODRM_RM, 0}, {2, PATCH_MODRM_REG, 1}, {5, PATCH_REL32_JMP, 2} } },
    { S_TEST_JZ,    sizeof(S_TEST_JZ),    5, { {0, PATCH_REX_R, 0}, {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_REG, 0}, {2, PATCH_MODRM_RM, 0}, {5, PATCH_REL32_JMP, 1} } },
    { S_TEST_JNZ,   sizeof(S_TEST_JNZ),   5, { {0, PATCH_REX_R, 0}, {0, PATCH_REX_B, 0}, {2, PATCH_MODRM_REG, 0}, {2, PATCH_MODRM_RM, 0}, {5, PATCH_REL32_JMP, 1} } },
    { S_SET_EQ,     sizeof(S_SET_EQ),     6, { {0, PATCH_REX_B, 1}, {0, PATCH_REX_R, 2}, {2, PATCH_MODRM_RM, 1}, {2, PATCH_MODRM_REG, 2}, {6, PATCH_REX_R, 0}, {9, PATCH_MODRM_REG, 0} } },
    { S_SET_NE,     sizeof(S_SET_NE),     6, { {0, PATCH_REX_B, 1}, {0, PATCH_REX_R, 2}, {2, PATCH_MODRM_RM, 1}, {2, PATCH_MODRM_REG, 2}, {6, PATCH_REX_R, 0}, {9, PATCH_MODRM_REG, 0} } },
    { S_SET_LT,     sizeof(S_SET_LT),     6, { {0, PATCH_REX_B, 1}, {0, PATCH_REX_R, 2}, {2, PATCH_MODRM_RM, 1}, {2, PATCH_MODRM_REG, 2}, {6, PATCH_REX_R, 0}, {9, PATCH_MODRM_REG, 0} } },
    { S_SET_LE,     sizeof(S_SET_LE),     6, { {0, PATCH_REX_B, 1}, {0, PATCH_REX_R, 2}, {2, PATCH_MODRM_RM, 1}, {2, PATCH_MODRM_REG, 2}, {6, PATCH_REX_R, 0}, {9, PATCH_MODRM_REG, 0} } },
    { S_SET_GT,     sizeof(S_SET_GT),     6, { {0, PATCH_REX_B, 1}, {0, PATCH_REX_R, 2}, {2, PATCH_MODRM_RM, 1}, {2, PATCH_MODRM_REG, 2}, {6, PATCH_REX_R, 0}, {9, PATCH_MODRM_REG, 0} } },
    { S_SET_GE,     sizeof(S_SET_GE),     6, { {0, PATCH_REX_B, 1}, {0, PATCH_REX_R, 2}, {2, PATCH_MODRM_RM, 1}, {2, PATCH_MODRM_REG, 2}, {6, PATCH_REX_R, 0}, {9, PATCH_MODRM_REG, 0} } },
    { S_NOT_R,      sizeof(S_NOT_R),      6, { {0, PATCH_REX_R, 1}, {0, PATCH_REX_B, 1}, {2, PATCH_MODRM_REG, 1}, {2, PATCH_MODRM_RM, 1}, {6, PATCH_REX_R, 0}, {9, PATCH_MODRM_REG, 0} } },
    { S_JMP,        sizeof(S_JMP),        1, { {1, PATCH_REL32_JMP, 0} } },
    { S_INPUT_I64,  sizeof(S_INPUT_I64),  3, { {10, PATCH_IMM64, 0}, {28, PATCH_REX_B, 1}, {30, PATCH_MODRM_RM, 1} } },
    { S_PRINT_I64,  sizeof(S_PRINT_I64),  3, { {8, PATCH_REX_R, 0}, {10, PATCH_MODRM_REG, 0}, {13, PATCH_IMM64, 1} } },
    { S_PRINT_STR,  sizeof(S_PRINT_STR),  2, { {10, PATCH_IMM64, 0}, {20, PATCH_IMM64, 1} } },
    { S_CALL_VOID,  sizeof(S_CALL_VOID),  1, { {10, PATCH_IMM64, 0} } },
    { S_CALL,       sizeof(S_CALL),       4, { {11, PATCH_DISP32_CTX, 0}, {17, PATCH_IMM64, 1}, {38, PATCH_REX_B, 2}, {40, PATCH_MODRM_RM, 2} } },
    { S_RET_VAL,    sizeof(S_RET_VAL),    2, { {0, PATCH_REX_R, 0}, {2, PATCH_MODRM_REG, 0} } },
    { S_RET_VOID,   sizeof(S_RET_VOID),   0, {} }
};

// ============================================================================
// 3. 64-BYTE ALIGNED LINE, DUAL-MAPPED ARENA & 2-CORE JIT ENGINE
// ============================================================================

struct alignas(64) BytecodeLine {
    uint64_t operands[5];
    uint32_t line_id;
    uint32_t next_line_a;
    uint32_t next_line_b;
    uint16_t dep_count;
    uint8_t  op_count;
    uint8_t  flags;
    uint8_t  opcodes[4];
    uint8_t  _pad[4];
};
static_assert(sizeof(BytecodeLine) == 64);

using JITFunc = int64_t (*)(int64_t* ctx);

struct FunctionUnit {
    std::vector<BytecodeLine> lines;
};

class DualMappedArena {
public:
    uint8_t* rw_ptr{nullptr};
    uint8_t* rx_ptr{nullptr};
    size_t   capacity{0};
    std::atomic<size_t> alloc_cursor{0};

    DualMappedArena(size_t size = 16 * 1024 * 1024) : capacity(size) {
#if defined(__linux__)
        int fd = memfd_create("geemeth_jit", 0);
        if (fd != -1) {
            if (ftruncate(fd, size) == 0) {
                rw_ptr = (uint8_t*)mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
                rx_ptr = (uint8_t*)mmap(nullptr, size, PROT_READ | PROT_EXEC, MAP_SHARED, fd, 0);
            }
            close(fd);
        }
#elif defined(_WIN32)
        HANDLE hMap = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_EXECUTE_READWRITE, 0, (DWORD)size, nullptr);
        if (hMap) {
            rw_ptr = (uint8_t*)MapViewOfFile(hMap, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, size);
            rx_ptr = (uint8_t*)MapViewOfFile(hMap, FILE_MAP_READ | FILE_MAP_EXECUTE, 0, 0, size);
            CloseHandle(hMap);
        }
#endif
        if (!rw_ptr || !rx_ptr || rw_ptr == MAP_FAILED || rx_ptr == MAP_FAILED) {
#if defined(_WIN32)
            rw_ptr = (uint8_t*)VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
#else
            rw_ptr = (uint8_t*)mmap(nullptr, size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
#endif
            rx_ptr = rw_ptr;
        }
    }

    ~DualMappedArena() {
#if defined(_WIN32)
        if (rw_ptr && rw_ptr != rx_ptr) UnmapViewOfFile(rw_ptr);
        if (rx_ptr && rx_ptr != rw_ptr) UnmapViewOfFile(rx_ptr);
        else if (rw_ptr == rx_ptr && rw_ptr) VirtualFree(rw_ptr, 0, MEM_RELEASE);
#elif defined(__unix__) || defined(__APPLE__)
        if (rw_ptr && rw_ptr != rx_ptr) munmap(rw_ptr, capacity);
        if (rx_ptr) munmap(rx_ptr, capacity);
#endif
    }

    size_t allocate(size_t sz) noexcept {
        size_t off = alloc_cursor.fetch_add((sz + 15) & ~15ULL, std::memory_order_relaxed);
        return (off + sz <= capacity) ? off : 0;
    }
};

class ExecutionEngine {
public:
    DualMappedArena arena;
    std::vector<std::atomic<JITFunc>> fn_table;
    std::atomic<size_t> next_job{0};
    std::thread         jit_threads[2];

    explicit ExecutionEngine(size_t num_funcs) : fn_table(num_funcs) {
        for (auto& f : fn_table) f.store(nullptr, std::memory_order_relaxed);
    }

    ~ExecutionEngine() {
        for (auto& th : jit_threads) if (th.joinable()) th.join();
    }

    JITFunc patch_function(const FunctionUnit& fn) noexcept {
        const auto& program = fn.lines;
        std::vector<size_t> line_offsets(program.size() + 1, 0);

        size_t total_size = sizeof(S_PROLOGUE) + sizeof(S_EPILOGUE) + 8;
        for (const auto& line : program) {
            for (int i = 0; i < line.op_count; ++i) {
                total_size += STENCIL_TABLE[line.opcodes[i]].length;
            }
        }

        size_t arena_off = arena.allocate(total_size);
        uint8_t* write_head = arena.rw_ptr + arena_off;
        size_t write_offset = 0;

        std::memcpy(write_head + write_offset, S_PROLOGUE, sizeof(S_PROLOGUE));
        write_offset += sizeof(S_PROLOGUE);

        struct JumpReloc { size_t patch_offset; uint32_t target_line; };
        std::vector<JumpReloc> pending_jumps;

        for (size_t l_idx = 0; l_idx < program.size(); ++l_idx) {
            line_offsets[l_idx] = write_offset;
            const auto& line = program[l_idx];

            uint8_t operand_cursor = 0;
            for (int i = 0; i < line.op_count; ++i) {
                const StencilEntry& st = STENCIL_TABLE[line.opcodes[i]];
                std::memcpy(write_head + write_offset, st.bytes, st.length);

                for (int r = 0; r < st.reloc_count; ++r) {
                    const auto& reloc = st.relocs[r];
                    uint8_t* patch_site = write_head + write_offset + reloc.code_offset;
                    uint64_t val = line.operands[operand_cursor + reloc.operand_idx];

                    switch (reloc.kind) {
                    case PATCH_REX_R:      patch_site[0] |= static_cast<uint8_t>(((val >> 3) & 1) << 2); break;
                    case PATCH_REX_B:      patch_site[0] |= static_cast<uint8_t>((val >> 3) & 1); break;
                    case PATCH_MODRM_REG:  patch_site[0] |= static_cast<uint8_t>((val & 7) << 3); break;
                    case PATCH_MODRM_RM:   patch_site[0] |= static_cast<uint8_t>(val & 7); break;
                    case PATCH_OP_ADD_REG: patch_site[0] = static_cast<uint8_t>(patch_site[0] + (val & 7)); break;
                    case PATCH_IMM8:       patch_site[0] = static_cast<uint8_t>(val); break;
                    case PATCH_IMM32: {
                        int32_t v32 = static_cast<int32_t>(val);
                        std::memcpy(patch_site, &v32, sizeof(v32));
                        break;
                    }
                    case PATCH_IMM64:      std::memcpy(patch_site, &val, sizeof(val)); break;
                    case PATCH_DISP32_CTX: {
                        int32_t disp = static_cast<int32_t>(val * 8);
                        std::memcpy(patch_site, &disp, sizeof(disp));
                        break;
                    }
                    case PATCH_REL32_JMP:
                        pending_jumps.push_back({ write_offset + reloc.code_offset, static_cast<uint32_t>(val) });
                        break;
                    default: break;
                    }
                }
                operand_cursor += st.reloc_count;
                write_offset += st.length;
            }
        }
        line_offsets[program.size()] = write_offset;

        write_head[write_offset++] = 0x31;
        write_head[write_offset++] = 0xC0;
        std::memcpy(write_head + write_offset, S_EPILOGUE, sizeof(S_EPILOGUE));

        for (const auto& jmp : pending_jumps) {
            size_t target_off = line_offsets[jmp.target_line];
            int32_t rel = static_cast<int32_t>(target_off) - static_cast<int32_t>(jmp.patch_offset + 4);
            std::memcpy(write_head + jmp.patch_offset, &rel, sizeof(rel));
        }

        return reinterpret_cast<JITFunc>(arena.rx_ptr + arena_off);
    }

    void compile_and_run(const std::vector<FunctionUnit>& funcs, int64_t* stack_base) {
        next_job.store(0, std::memory_order_relaxed);

        for (int core = 0; core < 2; ++core) {
            jit_threads[core] = std::thread([this, &funcs, core]() {
#if defined(__GLIBC__) && !defined(__ANDROID__)
                cpu_set_t cpuset;
                CPU_ZERO(&cpuset);
                CPU_SET(core, &cpuset);
                pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuset);
#elif defined(_WIN32)
                SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)(1ULL << core));
#endif
                while (true) {
                    size_t idx = next_job.fetch_add(1, std::memory_order_relaxed);
                    if (idx >= funcs.size()) break;
                    fn_table[idx].store(patch_function(funcs[idx]), std::memory_order_release);
                }
            });
        }

        JITFunc entry = nullptr;
        while (!(entry = fn_table[0].load(std::memory_order_acquire))) {
            cpu_pause();
        }

        g_compute_start_ns = now_ns();
        entry(stack_base);
        uint64_t t_end = now_ns();

        for (auto& th : jit_threads) if (th.joinable()) th.join();

        double compute_ms = static_cast<double>(t_end - g_compute_start_ns) / 1'000'000.0;
        writer().write_str("\n[Geemeth Compute Time: ");
        writer().write_i64(static_cast<int64_t>(compute_ms));
        writer().put_char('.');
        int64_t frac = static_cast<int64_t>((compute_ms - static_cast<int64_t>(compute_ms)) * 1000.0);
        if (frac < 100) writer().put_char('0');
        if (frac < 10)  writer().put_char('0');
        writer().write_i64(frac);
        writer().write_str(" ms]\n");
        writer().flush();
    }
};

} // namespace Geemeth

using namespace Geemeth;

// ============================================================================
// 4. LEXER
// ============================================================================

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
    std::vector<int> indent_stack{0};
    int pending_dedents = 0;
    bool at_line_start = true;

    char peek(size_t off = 0) const noexcept { return (pos + off < src.size()) ? src[pos + off] : '\0'; }
    char advance() noexcept { return pos < src.size() ? src[pos++] : '\0'; }
    bool match(char c) noexcept { if (peek() == c) { advance(); return true; } return false; }

public:
    explicit Lexer(std::string source) : src(std::move(source)) {}

    std::vector<Token> tokenize() {
        std::vector<Token> toks;
        while (pos < src.size()) {
            if (pending_dedents > 0) {
                --pending_dedents;
                toks.push_back({Tok::Dedent, "", 0});
                continue;
            }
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
                        ++pending_dedents;
                    }
                    if (pending_dedents > 0) {
                        --pending_dedents;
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

// ============================================================================
// 5. REGISTER-ALLOCATING COMPILER WITH LOOP INVERSION
// ============================================================================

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
    static constexpr uint8_t HW_VAR_REGS[5]  = { 12, 13, 14, 15, 5 };
    static constexpr uint8_t HW_TEMP_REGS[4] = { 8, 9, 10, 11 };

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
        return (s < 5) || (s >= 128 && s < 132);
    }
    static constexpr uint8_t slot_to_hw(uint8_t s) noexcept {
        if (s < 5) return HW_VAR_REGS[s];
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

    uint32_t emit(uint8_t op, uint64_t a0 = 0, uint64_t a1 = 0, uint64_t a2 = 0) {
        uint32_t id = static_cast<uint32_t>(lines().size());
        BytecodeLine l{};
        l.line_id = id;
        l.op_count = 1;
        l.opcodes[0] = op;
        l.operands[0] = a0;
        l.operands[1] = a1;
        l.operands[2] = a2;
        lines().push_back(l);
        return id;
    }

    uint8_t as_hw(Val v, uint8_t fallback_hw) {
        if (v.is_const) {
            emit(OP_LOAD_IMM_R, fallback_hw, static_cast<uint64_t>(v.imm));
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
                emit(OP_LOAD_IMM_R, slot_to_hw(dst_slot), static_cast<uint64_t>(v.imm));
            } else {
                emit(OP_LOAD_IMM_R, 0, static_cast<uint64_t>(v.imm));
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

public:
    std::vector<FunctionUnit> funcs;

    explicit Compiler(std::vector<Token> tokens) : toks(std::move(tokens)) {
        funcs.emplace_back();
        ctx_stack.push_back(FuncContext{0});
    }
    ~Compiler() { for (char* p : string_arena) delete[] p; }

    void compile(ExecutionEngine& engine) {
        engine_ptr = &engine;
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

            ctx_stack.push_back(std::move(fctx));
            for (uint8_t p = 0; p < pcount && p < 5; ++p) {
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

        // Inverted while loop: guard before entry, conditional jump-back at bottom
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

        // Inverted for loop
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
                uint8_t tmp = as_hw(Val{r_var, false, 0}, 0);
                emit(OP_ADD_RI8, tmp, 1);
                emit(OP_STORE_MEM, r_var, tmp);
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
                    uint8_t dh = as_hw(Val{dst, false, 0}, 0);
                    emit(OP_ADD_RI8, dh, static_cast<uint8_t>(static_cast<int8_t>(delta)));
                    commit_dst(dst, dh);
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
                    uint8_t lh = as_hw(lhs, 0);
                    bool test_nz = (op == Tok::Eq) ? !jump_if_true : jump_if_true;
                    return emit(test_nz ? OP_TEST_JNZ : OP_TEST_JZ, lh, target_line);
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
            uint8_t sop = (op == Tok::Eq) ? OP_SET_EQ : (op == Tok::Ne) ? OP_SET_NE :
                          (op == Tok::Lt) ? OP_SET_LT : (op == Tok::Le) ? OP_SET_LE :
                          (op == Tok::Gt) ? OP_SET_GT : OP_SET_GE;
            emit(sop, dh, lh, rh);
            commit_dst(tmp, dh);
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
                if (dh != lh) emit(OP_MOV_RR, dh, lh);
                emit(op == Tok::Plus ? OP_ADD_RR : OP_SUB_RR, dh, rh);
                commit_dst(dst, dh);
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
            uint8_t dst = (!more && target_slot >= 0) ? static_cast<uint8_t>(target_slot) : alloc_temp();
            if (op == Tok::Star) {
                uint8_t lh = as_hw(lhs, 0);
                uint8_t rh = as_hw(rhs, 1);
                uint8_t dh = dst_hw(dst, 0);
                if (dh != lh) emit(OP_MOV_RR, dh, lh);
                emit(OP_MUL_RR, dh, rh);
                commit_dst(dst, dh);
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

// ============================================================================
// 6. CLI ENTRY POINT
// ============================================================================

int main(int argc, char** argv) {
    if (argc < 2) {
        writer().write_str("Usage: geemeth <script.gsl>\n");
        writer().flush();
        return 1;
    }

    std::ifstream file(argv[1]);
    if (!file.is_open()) {
        writer().write_str("Error: cannot open file\n");
        writer().flush();
        return 1;
    }
    std::stringstream ss;
    ss << file.rdbuf();

    Lexer lexer(ss.str());
    auto tokens = lexer.tokenize();

    size_t fn_count = 1;
    for (const auto& tk : tokens) if (tk.type == Tok::Def) ++fn_count;

    ExecutionEngine engine(fn_count);
    Compiler compiler(std::move(tokens));
    compiler.compile(engine);

    alignas(64) static int64_t stack[65536] = {0};
    engine.compile_and_run(compiler.funcs, stack);
    return 0;
}