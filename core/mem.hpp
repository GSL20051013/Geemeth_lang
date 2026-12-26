#pragma once
#include "base.hpp"
#include <cstdlib>
#include <vector>

namespace Geemeth {

GSL_INLINE uint64_t wyhash_bytes(const void* data, size_t len) noexcept {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    uint64_t h = 0x9e3779b97f4a7c15ULL ^ (len * 0xbf58476d1ce4e5b9ULL);
    while (len >= 8) {
        uint64_t k; std::memcpy(&k, p, 8);
        k *= 0x9e3779b97f4a7c15ULL; k ^= k >> 32;
        h ^= k; h = (h << 27) | (h >> 37); h = h * 5 + 0x52dce729ULL;
        p += 8; len -= 8;
    }
    uint64_t tail = 0;
    for (size_t i = 0; i < len; ++i) tail |= static_cast<uint64_t>(p[i]) << (i * 8);
    h ^= tail * 0x94d049bb133111ebULL;
    h ^= h >> 30; h *= 0xbf58476d1ce4e5b9ULL; h ^= h >> 27; h *= 0x94d049bb133111ebULL;
    return h ^ (h >> 31);
}

GSL_INLINE uint64_t str_chunk_hash(int64_t ptr) noexcept {
    if (!ptr) return 0;
    const uint64_t* p = reinterpret_cast<const uint64_t*>(ptr);
    return wyhash_bytes(p, static_cast<size_t>(p[-1]));
}

GSL_INLINE bool str_chunk_eq(int64_t a, int64_t b) noexcept {
    if (a == b) return true;
    if (!a || !b) return false;
    const uint64_t* pa = reinterpret_cast<const uint64_t*>(a), *pb = reinterpret_cast<const uint64_t*>(b);
    if (pa[-1] != pb[-1]) return false;
    for (size_t i = 0, n = static_cast<size_t>((pa[-1] + 7) >> 3); i < n; ++i) if (pa[i] != pb[i]) return false;
    return true;
}
class BumpSlabArena {
    static constexpr size_t CHUNK_SIZE = 64 * 1024;
    std::vector<uint8_t*> chunks;
    size_t cursor{CHUNK_SIZE};
public:
    BumpSlabArena() = default;
    ~BumpSlabArena() { for (uint8_t* c : chunks) delete[] c; }
    BumpSlabArena(const BumpSlabArena&) = delete;
    BumpSlabArena& operator=(const BumpSlabArena&) = delete;
    BumpSlabArena(BumpSlabArena&& o) noexcept : chunks(std::move(o.chunks)), cursor(o.cursor) { o.cursor = CHUNK_SIZE; }
    BumpSlabArena& operator=(BumpSlabArena&& o) noexcept {
        if (this != &o) {
            for (uint8_t* c : chunks) delete[] c;
            chunks = std::move(o.chunks); cursor = o.cursor; o.cursor = CHUNK_SIZE;
        }
        return *this;
    }
    GSL_INLINE void* alloc(size_t bytes) noexcept {
        size_t al = (bytes + 7) & ~7ULL;
        if (GSL_UNLIKELY(al > 16384)) { uint8_t* b = new uint8_t[al]; chunks.push_back(b); return b; }
        if (GSL_UNLIKELY(cursor + al > CHUNK_SIZE)) { chunks.push_back(new uint8_t[CHUNK_SIZE]); cursor = 0; }
        void* p = chunks.back() + cursor; cursor += al; return p;
    }
    std::string_view copy_sv(std::string_view sv) noexcept {
        if (sv.empty()) return {};
        char* d = static_cast<char*>(alloc(sv.size() + 1));
        std::memcpy(d, sv.data(), sv.size()); d[sv.size()] = '\0';
        return {d, sv.size()};
    }
};

class FlatMap {
public:
    struct Slot { uint64_t key; uint64_t val; };
private:
    static GSL_INLINE uint64_t hash64(uint64_t x) noexcept { x ^= x >> 32; x *= 0x9e3779b97f4a7c15ULL; return x ^ (x >> 27); }
    uint32_t bits = 4;
    size_t cap = 16, grow_at = 12, count = 0;
    Slot* table = nullptr;
    bool has_zero = false;
    uint64_t zero_val = 0;
    GSL_INLINE uint64_t kh(uint64_t k) const noexcept { return str_keys ? str_chunk_hash(static_cast<int64_t>(k)) : hash64(k); }
    GSL_INLINE bool keq(uint64_t a, uint64_t b) const noexcept { return str_keys ? str_chunk_eq(static_cast<int64_t>(a), static_cast<int64_t>(b)) : (a == b); }

    GSL_NOINLINE void rehash(uint32_t nb) {
        size_t nc = 1ULL << nb, nm = nc - 1;
        Slot* nt = static_cast<Slot*>(std::calloc(nc, sizeof(Slot)));
        if (!nt) std::abort();
        for (size_t i = 0; i < cap; ++i) if (table[i].key) {
            size_t p = static_cast<size_t>(kh(table[i].key) & nm);
            while (nt[p].key) p = (p + 1) & nm;
            nt[p] = table[i];
        }
        std::free(table); table = nt; bits = nb; cap = nc; grow_at = (nc * 3) >> 2;
    }
public:
    bool str_keys = false;
    uint8_t val_type = TY_INT;
    explicit FlatMap(bool sk = false, uint8_t vt = TY_INT)
        : table(static_cast<Slot*>(std::calloc(cap, sizeof(Slot)))), str_keys(sk), val_type(vt) { if (!table) std::abort(); }
    ~FlatMap() { std::free(table); }
    FlatMap(const FlatMap&) = delete; FlatMap& operator=(const FlatMap&) = delete;

    GSL_INLINE int64_t size() const noexcept { return static_cast<int64_t>(count) + (has_zero ? 1 : 0); }
    inline void clear() noexcept { std::memset(table, 0, cap * sizeof(Slot)); count = 0; has_zero = false; zero_val = 0; }

    GSL_INLINE void set(uint64_t k, uint64_t v) {
        if (GSL_UNLIKELY(k == 0)) { has_zero = true; zero_val = v; return; }
        if (GSL_UNLIKELY(count >= grow_at)) rehash(bits + 1);
        size_t mask = cap - 1, p = static_cast<size_t>(kh(k) & mask);
        while (table[p].key) { if (keq(table[p].key, k)) { table[p].val = v; return; } p = (p + 1) & mask; }
        table[p] = {k, v}; ++count;
    }
    GSL_INLINE bool try_get(uint64_t k, uint64_t& out) const noexcept {
        if (GSL_UNLIKELY(k == 0)) { if (!has_zero) return false; out = zero_val; return true; }
        size_t mask = cap - 1, p = static_cast<size_t>(kh(k) & mask);
        while (uint64_t tk = table[p].key) { if (keq(tk, k)) { out = table[p].val; return true; } p = (p + 1) & mask; }
        return false;
    }
    inline bool erase(uint64_t k, uint64_t& out) noexcept {
        if (GSL_UNLIKELY(k == 0)) { if (!has_zero) return false; out = zero_val; has_zero = false; zero_val = 0; return true; }
        size_t mask = cap - 1, pos = static_cast<size_t>(kh(k) & mask);
        while (uint64_t tk = table[pos].key) { if (keq(tk, k)) goto found; pos = (pos + 1) & mask; }
        return false;
    found:
        out = table[pos].val; --count;
        size_t hole = pos, cur = (hole + 1) & mask;
        while (table[cur].key) {
            size_t home = static_cast<size_t>(kh(table[cur].key) & mask);
            if (((cur - home) & mask) >= ((cur - hole) & mask)) { table[hole] = table[cur]; hole = cur; }
            cur = (cur + 1) & mask;
        }
        table[hole] = {0, 0}; return true;
    }
    template <typename Fn> void for_each(Fn&& fn) const {
        if (has_zero) fn(uint64_t(0), zero_val);
        for (size_t i = 0; i < cap; ++i) if (table[i].key) fn(table[i].key, table[i].val);
    }
};

struct ListAllocator {
    BumpSlabArena slab; std::vector<int64_t*> buffers;
    ~ListAllocator() { for (int64_t* b : buffers) delete[] b; }
    GSL_INLINE ListObj* alloc_list(int64_t len, int64_t cap, int64_t* buf, uint8_t etype = TY_INT, uint8_t is_tup = 0) noexcept {
        buffers.push_back(buf);
        auto* lo = static_cast<ListObj*>(slab.alloc(sizeof(ListObj)));
        lo->len = len; lo->cap = cap; lo->data = buf; lo->elem_type = etype; lo->is_tuple = is_tup;
        return lo;
    }
};
struct DictAllocator {
    std::vector<FlatMap*> maps;
    ~DictAllocator() { for (FlatMap* m : maps) delete m; }
    GSL_INLINE FlatMap* alloc_map(bool sk, uint8_t vt = TY_INT) noexcept { FlatMap* m = new FlatMap(sk, vt); maps.push_back(m); return m; }
};

inline ListAllocator& list_alloc() noexcept { thread_local ListAllocator a; return a; }
inline BumpSlabArena& str_slab()   noexcept { thread_local BumpSlabArena a; return a; }
inline BumpSlabArena& obj_slab()   noexcept { thread_local BumpSlabArena a; return a; }
inline DictAllocator& dict_alloc() noexcept { thread_local DictAllocator a; return a; }

GSL_INLINE int64_t* alloc_obj_mem(size_t slots) noexcept {
    int64_t* m = static_cast<int64_t*>(obj_slab().alloc(slots * 8));
    std::memset(m, 0, slots * 8); return m;
}
GSL_INLINE int64_t alloc_str_bytes(const char* src, int64_t len) noexcept {
    if (len < 0) len = 0;
    size_t nc = static_cast<size_t>((len + 7) >> 3); if (!nc) nc = 1;
    uint64_t* raw = static_cast<uint64_t*>(str_slab().alloc((nc + 1) * 8));
    raw[0] = static_cast<uint64_t>(len); raw[nc] = 0;
    if (len > 0 && src) std::memcpy(raw + 1, src, static_cast<size_t>(len));
    else if (nc == 1) raw[1] = 0;
    return reinterpret_cast<int64_t>(raw + 1);
}

struct ListBuilder {
    int64_t* buf; int64_t len{0}, cap;
    explicit ListBuilder(int64_t ic = 16) : buf(new int64_t[static_cast<size_t>(ic)]()), cap(ic) {}
    GSL_INLINE void push(int64_t v) noexcept { if (GSL_UNLIKELY(len >= cap)) grow(); buf[len++] = v; }
    GSL_NOINLINE void grow() noexcept {
        int64_t nc = cap * 2; int64_t* nb = new int64_t[static_cast<size_t>(nc)]();
        std::memcpy(nb, buf, static_cast<size_t>(len) * 8); delete[] buf; buf = nb; cap = nc;
    }
    GSL_INLINE int64_t finish(uint8_t etype = TY_INT, uint8_t is_tup = 0) noexcept {
        return reinterpret_cast<int64_t>(list_alloc().alloc_list(len, cap, buf, etype, is_tup));
    }
};

extern "C" {
inline int64_t gsl_bridge_arr_oob_get(int64_t ptr, int64_t idx) noexcept {
    auto* lo = reinterpret_cast<ListObj*>(ptr); if (!lo) return 0;
    if (idx < 0 && idx + lo->len >= 0) return lo->data[idx + lo->len];
    char buf[96];
    std::snprintf(buf, sizeof(buf), "[Geemeth Warning] IndexError: list index %lld out of bounds (len=%lld)",
                  static_cast<long long>(idx), static_cast<long long>(lo->len));
    emit_warning(buf); return 0;
}
inline void gsl_bridge_arr_oob_set(int64_t ptr, int64_t idx, int64_t val) noexcept {
    auto* lo = reinterpret_cast<ListObj*>(ptr); if (!lo) return;
    if (idx < 0 && idx + lo->len >= 0) { lo->data[idx + lo->len] = val; return; }
    char buf[96];
    std::snprintf(buf, sizeof(buf), "[Geemeth Warning] IndexError: list assignment index %lld out of bounds (len=%lld)",
                  static_cast<long long>(idx), static_cast<long long>(lo->len));
    emit_warning(buf);
}
}

template <typename V>
class StrFlatMap {
public:
    struct Slot { uint64_t hash{0}; const char* key{nullptr}; uint32_t len{0}; V val{}; };
private:
    BumpSlabArena key_arena;
    std::vector<Slot> slots;
    size_t cnt{0};

    void rehash(size_t nc) {
        std::vector<Slot> ns(nc); size_t m = nc - 1;
        for (auto& s : slots) if (s.key) {
            size_t p = static_cast<size_t>(s.hash & m);
            while (ns[p].key) p = (p + 1) & m;
            ns[p] = std::move(s);
        }
        slots = std::move(ns);
    }
    GSL_INLINE static bool eq_sv(const Slot& s, uint64_t h, std::string_view sv) noexcept {
        return s.hash == h && s.len == sv.size() && (!sv.size() || std::memcmp(s.key, sv.data(), sv.size()) == 0);
    }
public:
    StrFlatMap() : slots(16) {}
    explicit StrFlatMap(size_t cap) : slots(cap) {}
    StrFlatMap(const StrFlatMap&) = delete; StrFlatMap& operator=(const StrFlatMap&) = delete;
    StrFlatMap(StrFlatMap&& o) noexcept = default;
    StrFlatMap& operator=(StrFlatMap&& o) noexcept = default;

    GSL_INLINE size_t size() const noexcept { return cnt; }
    GSL_INLINE bool empty() const noexcept { return !cnt; }
    void clear() noexcept { for (auto& s : slots) { s.key = nullptr; s.val = V{}; } cnt = 0; }

    GSL_INLINE V* find_ptr(std::string_view sv) noexcept {
        if (slots.empty()) return nullptr;
        uint64_t h = wyhash_bytes(sv.data(), sv.size());
        size_t m = slots.size() - 1, p = static_cast<size_t>(h & m);
        while (slots[p].key) { if (eq_sv(slots[p], h, sv)) return &slots[p].val; p = (p + 1) & m; }
        return nullptr;
    }
    GSL_INLINE const V* find_ptr(std::string_view sv) const noexcept { return const_cast<StrFlatMap*>(this)->find_ptr(sv); }
    GSL_INLINE bool count(std::string_view sv) const noexcept { return find_ptr(sv) != nullptr; }
    GSL_INLINE const V& at(std::string_view sv) const noexcept { return *find_ptr(sv); }
    GSL_INLINE V& at(std::string_view sv) noexcept { return *find_ptr(sv); }

    V& operator[](std::string_view sv) {
        if ((cnt + 1) * 4 >= slots.size() * 3) rehash(slots.empty() ? 16 : slots.size() * 2);
        uint64_t h = wyhash_bytes(sv.data(), sv.size());
        size_t m = slots.size() - 1, p = static_cast<size_t>(h & m);
        while (slots[p].key) { if (eq_sv(slots[p], h, sv)) return slots[p].val; p = (p + 1) & m; }
        auto cp = key_arena.copy_sv(sv);
        slots[p] = {h, cp.empty() ? "" : cp.data(), static_cast<uint32_t>(sv.size()), V{}}; ++cnt;
        return slots[p].val;
    }
    bool erase(std::string_view sv) noexcept {
        if (slots.empty()) return false;
        uint64_t h = wyhash_bytes(sv.data(), sv.size());
        size_t m = slots.size() - 1, pos = static_cast<size_t>(h & m);
        while (slots[pos].key) { if (eq_sv(slots[pos], h, sv)) goto found; pos = (pos + 1) & m; }
        return false;
    found:
        --cnt; size_t hole = pos, cur = (hole + 1) & m;
        while (slots[cur].key) {
            size_t home = static_cast<size_t>(slots[cur].hash & m);
            if (((cur - home) & m) >= ((cur - hole) & m)) { slots[hole] = std::move(slots[cur]); hole = cur; }
            cur = (cur + 1) & m;
        }
        slots[hole].key = nullptr; slots[hole].val = V{}; return true;
    }
    template <typename Fn> void for_each(Fn&& fn) const {
        for (const auto& s : slots) if (s.key) fn(std::string_view(s.key, s.len), s.val);
    }
};

class StrFlatSet {
    struct Empty {};
    StrFlatMap<Empty> inner;
public:
    StrFlatSet() = default;
    explicit StrFlatSet(size_t cap) : inner(cap) {}
    GSL_INLINE size_t size() const noexcept { return inner.size(); }
    GSL_INLINE bool empty() const noexcept { return inner.empty(); }
    GSL_INLINE bool count(std::string_view sv) const noexcept { return inner.count(sv); }
    GSL_INLINE void insert(std::string_view sv) { inner[sv]; }
    GSL_INLINE void erase(std::string_view sv) noexcept { inner.erase(sv); }
    void clear() noexcept { inner.clear(); }
    template <typename Fn> void for_each(Fn&& fn) const { inner.for_each([&](std::string_view k, const Empty&) { fn(k); }); }
};

} // namespace Geemeth