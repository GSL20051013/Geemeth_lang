#pragma once
#include "geemeth_stencils.hpp"
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstring>
#include <thread>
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