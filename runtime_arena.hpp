#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>

#if defined(__unix__) || defined(__APPLE__)
#include <sys/mman.h>
#include <unistd.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#ifndef MAP_FAILED
#define MAP_FAILED ((void*)(intptr_t)-1)
#endif

namespace Geemeth {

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

} // namespace Geemeth