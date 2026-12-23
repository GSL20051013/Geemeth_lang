#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <chrono>
#include <vector>
#include <atomic>
#include <thread>
#include <charconv>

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
// 1. GSL FAST I/O (Syscall-buffered, from your original architecture)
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
            ::write(STDOUT_FILENO, buf, pos);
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

// Runtime globals shared with stencils
inline uint64_t g_compute_start_ns = 0;

extern "C" {
    // ABI bridges called by JIT machine code
    inline int64_t gsl_bridge_input() noexcept {
        int64_t v = reader().read_int64();
        g_compute_start_ns = now_ns(); // START TIMER IMMEDIATELY AFTER INPUT
        return v;
    }
    inline void gsl_bridge_print_i64(int64_t v) noexcept {
        writer().write_i64(v);
        writer().put_nl();
        writer().flush();
    }
    inline void gsl_bridge_print_str(const char* s) noexcept {
        writer().write_str(s);
        writer().flush();
    }
}

// ============================================================================
// 2. HARDWARE INTRINSICS
// ============================================================================

static inline void prefetch_l1(const void* ptr) noexcept {
    if (!ptr) return;
#if defined(__GNUC__) || defined(__clang__)
    __builtin_prefetch(ptr, 0, 3);
#elif defined(_MSC_VER) || defined(__x86_64__) || defined(_M_X64)
    _mm_prefetch(reinterpret_cast<const char*>(ptr), _MM_HINT_T0);
#endif
}

// ============================================================================
// 3. STENCIL TABLE & RELOCATIONS
// ============================================================================

enum PatchKind : uint8_t {
    PATCH_NONE = 0,
    PATCH_DISP32_CTX,
    PATCH_IMM64,
    PATCH_REL32_JMP,
    PATCH_FUNC_PTR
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
    PatchReloc     relocs[4];
};

#if defined(_WIN32)
#define CTX_BYTE 0x81
#define CTX_RDX_STORE 0x91
#else
#define CTX_BYTE 0x87
#define CTX_RDX_STORE 0x97
#endif

// Arithmetic
static const uint8_t S_LOAD_IMM[] = {
    0x48, 0xB8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // movabs rax, imm64
    0x48, 0x89, CTX_BYTE, 0x00, 0x00, 0x00, 0x00                 // mov [ctx + disp32], rax
};

static const uint8_t S_MOV[] = {
    0x48, 0x8B, CTX_BYTE, 0x00, 0x00, 0x00, 0x00,               // mov rax, [ctx + src]
    0x48, 0x89, CTX_BYTE, 0x00, 0x00, 0x00, 0x00                // mov [ctx + dst], rax
};

static const uint8_t S_ADD_I64[] = {
    0x48, 0x8B, CTX_BYTE, 0x00, 0x00, 0x00, 0x00,               // mov rax, [ctx + s1]
    0x48, 0x03, CTX_BYTE, 0x00, 0x00, 0x00, 0x00,               // add rax, [ctx + s2]
    0x48, 0x89, CTX_BYTE, 0x00, 0x00, 0x00, 0x00                // mov [ctx + dst], rax
};

static const uint8_t S_SUB_I64[] = {
    0x48, 0x8B, CTX_BYTE, 0x00, 0x00, 0x00, 0x00,
    0x48, 0x2B, CTX_BYTE, 0x00, 0x00, 0x00, 0x00,
    0x48, 0x89, CTX_BYTE, 0x00, 0x00, 0x00, 0x00
};

static const uint8_t S_MUL_I64[] = {
    0x48, 0x8B, CTX_BYTE, 0x00, 0x00, 0x00, 0x00,
    0x48, 0x0F, 0xAF, CTX_BYTE, 0x00, 0x00, 0x00, 0x00,
    0x48, 0x89, CTX_BYTE, 0x00, 0x00, 0x00, 0x00
};

static const uint8_t S_MOD_I64[] = {
    0x48, 0x8B, CTX_BYTE, 0x00, 0x00, 0x00, 0x00,               // mov rax, [ctx + s1]
    0x48, 0x99,                                                 // cqo
    0x48, 0xF7, CTX_BYTE, 0x00, 0x00, 0x00, 0x00,               // idiv qword [ctx + s2]
    0x48, 0x89, CTX_RDX_STORE, 0x00, 0x00, 0x00, 0x00          // mov [ctx + dst], rdx
};

// Comparisons
#define DEFINE_CMP_STENCIL(name, cc_byte) \
static const uint8_t name[] = { \
    0x48, 0x8B, CTX_BYTE, 0x00, 0x00, 0x00, 0x00, \
    0x48, 0x3B, CTX_BYTE, 0x00, 0x00, 0x00, 0x00, \
    0x0F, cc_byte, 0xC0,                           \
    0x48, 0x0F, 0xB6, 0xC0,                       \
    0x48, 0x89, CTX_BYTE, 0x00, 0x00, 0x00, 0x00  \
}

DEFINE_CMP_STENCIL(S_CMP_EQ, 0x94);
DEFINE_CMP_STENCIL(S_CMP_NE, 0x95);
DEFINE_CMP_STENCIL(S_CMP_LT, 0x9C);
DEFINE_CMP_STENCIL(S_CMP_LE, 0x9E);
DEFINE_CMP_STENCIL(S_CMP_GT, 0x9F);
DEFINE_CMP_STENCIL(S_CMP_GE, 0x9D);

// Control flow
static const uint8_t S_JMP[] = { 0xE9, 0x00, 0x00, 0x00, 0x00 };

static const uint8_t S_JMP_ZERO[] = {
    0x48, 0x83, CTX_BYTE, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0F, 0x84, 0x00, 0x00, 0x00, 0x00
};

static const uint8_t S_JMP_NOT_ZERO[] = {
    0x48, 0x83, CTX_BYTE, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0F, 0x85, 0x00, 0x00, 0x00, 0x00
};

static const uint8_t S_RET[] = { 0xC3 };

// I/O Syscall Bridges
#if defined(_WIN32)
// Input -> preserves RBX(ctx), calls gsl_bridge_input, stores rax -> [rbx + dst]
static const uint8_t S_INPUT_I64[] = {
    0x48, 0x83, 0xEC, 0x28,                                     // sub rsp, 40 (Win64 shadow)
    0x48, 0xB8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // movabs rax, &gsl_bridge_input
    0xFF, 0xD0,                                                 // call rax
    0x48, 0x83, 0xC4, 0x28,                                     // add rsp, 40
    0x48, 0x89, 0x83, 0x00, 0x00, 0x00, 0x00                   // mov [rbx + dst], rax
};

// Print I64 -> rcx = [rbx + src]; call gsl_bridge_print_i64
static const uint8_t S_PRINT_I64[] = {
    0x48, 0x8B, 0x8B, 0x00, 0x00, 0x00, 0x00,                   // mov rcx, [rbx + src]
    0x48, 0x83, 0xEC, 0x28,                                     // sub rsp, 40
    0x48, 0xB8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // movabs rax, &gsl_bridge_print_i64
    0xFF, 0xD0,                                                 // call rax
    0x48, 0x83, 0xC4, 0x28                                      // add rsp, 40
};

// Print Str -> rcx = imm64 (const char*); call gsl_bridge_print_str
static const uint8_t S_PRINT_STR[] = {
    0x48, 0xB9, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // movabs rcx, str_ptr
    0x48, 0x83, 0xEC, 0x28,                                     // sub rsp, 40
    0x48, 0xB8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // movabs rax, &gsl_bridge_print_str
    0xFF, 0xD0,                                                 // call rax
    0x48, 0x83, 0xC4, 0x28                                      // add rsp, 40
};
#else
// SysV Unix: rdi = ctx
static const uint8_t S_INPUT_I64[] = {
    0x48, 0xB8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xFF, 0xD0,
    0x48, 0x89, 0x83, 0x00, 0x00, 0x00, 0x00
};
static const uint8_t S_PRINT_I64[] = {
    0x48, 0x8B, 0xBF, 0x00, 0x00, 0x00, 0x00,
    0x48, 0xB8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xFF, 0xD0
};
static const uint8_t S_PRINT_STR[] = {
    0x48, 0xBF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x48, 0xB8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xFF, 0xD0
};
#endif

static constexpr uint8_t OP_NONE         = 0;
static constexpr uint8_t OP_LOAD_IMM     = 1;
static constexpr uint8_t OP_MOV          = 2;
static constexpr uint8_t OP_ADD_I64      = 3;
static constexpr uint8_t OP_SUB_I64      = 4;
static constexpr uint8_t OP_MUL_I64      = 5;
static constexpr uint8_t OP_MOD_I64      = 6;
static constexpr uint8_t OP_CMP_EQ       = 7;
static constexpr uint8_t OP_CMP_NE       = 8;
static constexpr uint8_t OP_CMP_LT       = 9;
static constexpr uint8_t OP_CMP_LE       = 10;
static constexpr uint8_t OP_CMP_GT       = 11;
static constexpr uint8_t OP_CMP_GE       = 12;
static constexpr uint8_t OP_JMP          = 13;
static constexpr uint8_t OP_JMP_ZERO     = 14;
static constexpr uint8_t OP_JMP_NOT_ZERO = 15;
static constexpr uint8_t OP_INPUT_I64    = 16;
static constexpr uint8_t OP_PRINT_I64    = 17;
static constexpr uint8_t OP_PRINT_STR    = 18;
static constexpr uint8_t OP_RET          = 19;

inline const StencilEntry STENCIL_TABLE[256] = {
    {},
    { S_LOAD_IMM,     sizeof(S_LOAD_IMM),     2, { {2, PATCH_IMM64, 0}, {13, PATCH_DISP32_CTX, 1} } },
    { S_MOV,          sizeof(S_MOV),          2, { {3, PATCH_DISP32_CTX, 0}, {10, PATCH_DISP32_CTX, 1} } },
    { S_ADD_I64,      sizeof(S_ADD_I64),      3, { {3, PATCH_DISP32_CTX, 0}, {10, PATCH_DISP32_CTX, 1}, {17, PATCH_DISP32_CTX, 2} } },
    { S_SUB_I64,      sizeof(S_SUB_I64),      3, { {3, PATCH_DISP32_CTX, 0}, {10, PATCH_DISP32_CTX, 1}, {17, PATCH_DISP32_CTX, 2} } },
    { S_MUL_I64,      sizeof(S_MUL_I64),      3, { {3, PATCH_DISP32_CTX, 0}, {11, PATCH_DISP32_CTX, 1}, {18, PATCH_DISP32_CTX, 2} } },
    { S_MOD_I64,      sizeof(S_MOD_I64),      3, { {3, PATCH_DISP32_CTX, 0}, {9, PATCH_DISP32_CTX, 1}, {16, PATCH_DISP32_CTX, 2} } },
    { S_CMP_EQ,       sizeof(S_CMP_EQ),       3, { {3, PATCH_DISP32_CTX, 0}, {10, PATCH_DISP32_CTX, 1}, {24, PATCH_DISP32_CTX, 2} } },
    { S_CMP_NE,       sizeof(S_CMP_NE),       3, { {3, PATCH_DISP32_CTX, 0}, {10, PATCH_DISP32_CTX, 1}, {24, PATCH_DISP32_CTX, 2} } },
    { S_CMP_LT,       sizeof(S_CMP_LT),       3, { {3, PATCH_DISP32_CTX, 0}, {10, PATCH_DISP32_CTX, 1}, {24, PATCH_DISP32_CTX, 2} } },
    { S_CMP_LE,       sizeof(S_CMP_LE),       3, { {3, PATCH_DISP32_CTX, 0}, {10, PATCH_DISP32_CTX, 1}, {24, PATCH_DISP32_CTX, 2} } },
    { S_CMP_GT,       sizeof(S_CMP_GT),       3, { {3, PATCH_DISP32_CTX, 0}, {10, PATCH_DISP32_CTX, 1}, {24, PATCH_DISP32_CTX, 2} } },
    { S_CMP_GE,       sizeof(S_CMP_GE),       3, { {3, PATCH_DISP32_CTX, 0}, {10, PATCH_DISP32_CTX, 1}, {24, PATCH_DISP32_CTX, 2} } },
    { S_JMP,          sizeof(S_JMP),          1, { {1, PATCH_REL32_JMP, 0} } },
    { S_JMP_ZERO,     sizeof(S_JMP_ZERO),     2, { {3, PATCH_DISP32_CTX, 0}, {10, PATCH_REL32_JMP, 1} } },
    { S_JMP_NOT_ZERO, sizeof(S_JMP_NOT_ZERO), 2, { {3, PATCH_DISP32_CTX, 0}, {10, PATCH_REL32_JMP, 1} } },
    { S_INPUT_I64,    sizeof(S_INPUT_I64),    2, { {6, PATCH_FUNC_PTR, 0}, {23, PATCH_DISP32_CTX, 1} } },
    { S_PRINT_I64,    sizeof(S_PRINT_I64),    2, { {3, PATCH_DISP32_CTX, 0}, {13, PATCH_FUNC_PTR, 1} } },
    { S_PRINT_STR,    sizeof(S_PRINT_STR),    2, { {2, PATCH_IMM64, 0}, {18, PATCH_FUNC_PTR, 1} } },
    { S_RET,          sizeof(S_RET),          0, {} }
};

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

using JITFunc = void (*)(int64_t* ctx);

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

    size_t allocate(size_t sz) noexcept {
        size_t off = alloc_cursor.fetch_add((sz + 15) & ~15ULL, std::memory_order_relaxed);
        return (off + sz <= capacity) ? off : 0;
    }
};

class ExecutionEngine {
public:
    DualMappedArena arena;

    JITFunc compile_program(const std::vector<BytecodeLine>& program) noexcept {
        std::vector<size_t> line_offsets(program.size() + 1, 0);

        // Prologue: push rbx; mov rbx, rcx/rdi
#if defined(_WIN32)
        static const uint8_t PROLOGUE[] = { 0x53, 0x48, 0x89, 0xCB };
#else
        static const uint8_t PROLOGUE[] = { 0x53, 0x48, 0x89, 0xFB };
#endif
        static const uint8_t EPILOGUE[] = { 0x5B, 0xC3 }; // pop rbx; ret

        size_t total_size = sizeof(PROLOGUE) + sizeof(EPILOGUE);
        for (const auto& line : program) {
            for (int i = 0; i < line.op_count; ++i) {
                total_size += STENCIL_TABLE[line.opcodes[i]].length;
            }
        }

        size_t arena_off = arena.allocate(total_size);
        uint8_t* write_head = arena.rw_ptr + arena_off;
        size_t write_offset = 0;

        std::memcpy(write_head + write_offset, PROLOGUE, sizeof(PROLOGUE));
        write_offset += sizeof(PROLOGUE);

        struct JumpReloc {
            size_t patch_offset;
            uint32_t target_line;
        };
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

                    if (reloc.kind == PATCH_DISP32_CTX) {
                        int32_t disp = static_cast<int32_t>(val * 8);
                        std::memcpy(patch_site, &disp, sizeof(disp));
                    } else if (reloc.kind == PATCH_IMM64) {
                        std::memcpy(patch_site, &val, sizeof(val));
                    } else if (reloc.kind == PATCH_FUNC_PTR) {
                        std::memcpy(patch_site, &val, sizeof(val));
                    } else if (reloc.kind == PATCH_REL32_JMP) {
                        pending_jumps.push_back({ write_offset + reloc.code_offset, static_cast<uint32_t>(val) });
                    }
                }
                operand_cursor += st.reloc_count;
                write_offset += st.length;
            }
        }
        line_offsets[program.size()] = write_offset;

        std::memcpy(write_head + write_offset, EPILOGUE, sizeof(EPILOGUE));

        for (const auto& jmp : pending_jumps) {
            size_t target_off = line_offsets[jmp.target_line];
            int32_t rel = static_cast<int32_t>(target_off) - static_cast<int32_t>(jmp.patch_offset + 4);
            std::memcpy(write_head + jmp.patch_offset, &rel, sizeof(rel));
        }

        return reinterpret_cast<JITFunc>(arena.rx_ptr + arena_off);
    }
};

} // namespace Geemeth