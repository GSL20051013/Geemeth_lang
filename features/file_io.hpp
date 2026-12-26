#pragma once
#include "../jit/ctx.hpp"
#include "str.hpp"
#include "list.hpp"

namespace Geemeth {

struct FileHandle {
    std::FILE*  fp{nullptr};
    bool        closed{false};
    bool        is_mem{false};
    std::string mem;
    size_t      mpos{0};
};

struct FilePool {
    std::vector<FileHandle*> files;
    ~FilePool() {
        for (FileHandle* f : files) {
            if (f->fp && !f->closed) std::fclose(f->fp);
            delete f;
        }
    }
    FileHandle* create(std::FILE* fp) {
        auto* h = new FileHandle{fp, fp == nullptr, false, {}, 0};
        files.push_back(h);
        return h;
    }
};
inline FilePool& file_pool() noexcept { thread_local FilePool p; return p; }

extern "C" {
inline int64_t gsl_bridge_file_open(int64_t path_ptr, int64_t mode_ptr) noexcept {
    auto ps = sv_from_str(path_ptr), ms = sv_from_str(mode_ptr);
    if (ps.empty() || ps.size() >= 1024 || ms.size() >= 16) return 0;
    char pbuf[1024], mbuf[16];
    std::memcpy(pbuf, ps.data(), ps.size()); pbuf[ps.size()] = '\0';
    if (ms.empty()) { mbuf[0] = 'r'; mbuf[1] = '\0'; }
    else { std::memcpy(mbuf, ms.data(), ms.size()); mbuf[ms.size()] = '\0'; }
    std::FILE* fp = std::fopen(pbuf, mbuf);
    if (!fp) {
        exc_state().code = EXC_FILE;
        std::snprintf(exc_state().msg, sizeof(exc_state().msg), "FileNotFoundError: cannot open '%s'", pbuf);
        emit_warning("[Geemeth Warning] FileNotFoundError: cannot open file");
    }
    return reinterpret_cast<int64_t>(file_pool().create(fp));
}
inline int64_t gsl_bridge_file_close(int64_t fh_ptr) noexcept {
    auto* h = reinterpret_cast<FileHandle*>(fh_ptr);
    if (h) { if (h->fp && !h->closed) std::fclose(h->fp); h->closed = true; }
    return 0;
}
inline int64_t gsl_bridge_file_flush(int64_t fh_ptr) noexcept {
    auto* h = reinterpret_cast<FileHandle*>(fh_ptr);
    if (h && h->fp && !h->closed) std::fflush(h->fp);
    return 0;
}
inline int64_t gsl_bridge_file_write(int64_t fh_ptr, int64_t str_ptr) noexcept {
    auto* h = reinterpret_cast<FileHandle*>(fh_ptr);
    if (!h || h->closed) return 0;
    auto sv = sv_from_str(str_ptr);
    if (h->is_mem) {
        if (h->mpos == h->mem.size()) h->mem.append(sv);
        else { if (h->mpos + sv.size() > h->mem.size()) h->mem.resize(h->mpos + sv.size()); std::memcpy(h->mem.data() + h->mpos, sv.data(), sv.size()); }
        h->mpos += sv.size(); return static_cast<int64_t>(sv.size());
    }
    if (!h->fp) return 0;
    if (!sv.empty()) std::fwrite(sv.data(), 1, sv.size(), h->fp);
    return static_cast<int64_t>(sv.size());
}
inline int64_t gsl_bridge_file_read(int64_t fh_ptr, int64_t n) noexcept {
    auto* h = reinterpret_cast<FileHandle*>(fh_ptr);
    if (!h || h->closed) return alloc_str_bytes(nullptr, 0);
    if (h->is_mem) {
        size_t avail = (h->mpos < h->mem.size()) ? (h->mem.size() - h->mpos) : 0;
        size_t take = (n < 0 || static_cast<size_t>(n) > avail) ? avail : static_cast<size_t>(n);
        int64_t r = alloc_str_bytes(h->mem.data() + h->mpos, static_cast<int64_t>(take));
        h->mpos += take; return r;
    }
    if (!h->fp) return alloc_str_bytes(nullptr, 0);
    std::string out;
    if (n < 0) {
        char buf[4096];
        while (size_t got = std::fread(buf, 1, sizeof(buf), h->fp)) out.append(buf, got);
    } else if (n > 0) {
        out.resize(static_cast<size_t>(n));
        out.resize(std::fread(out.data(), 1, static_cast<size_t>(n), h->fp));
    }
    return alloc_str_bytes(out.data(), static_cast<int64_t>(out.size()));
}
inline int64_t gsl_bridge_file_readline(int64_t fh_ptr) noexcept {
    auto* h = reinterpret_cast<FileHandle*>(fh_ptr);
    if (!h || h->closed) return alloc_str_bytes(nullptr, 0);
    if (h->is_mem) {
        if (h->mpos >= h->mem.size()) return alloc_str_bytes(nullptr, 0);
        size_t nl = h->mem.find('\n', h->mpos);
        size_t end_p = (nl == std::string::npos) ? h->mem.size() : (nl + 1);
        int64_t r = alloc_str_bytes(h->mem.data() + h->mpos, static_cast<int64_t>(end_p - h->mpos));
        h->mpos = end_p; return r;
    }
    if (!h->fp) return alloc_str_bytes(nullptr, 0);
    std::string line; int c;
    while ((c = std::fgetc(h->fp)) != EOF) {
        if (c == '\r') continue;
        line.push_back(static_cast<char>(c));
        if (c == '\n') break;
    }
    return alloc_str_bytes(line.data(), static_cast<int64_t>(line.size()));
}
inline int64_t gsl_bridge_file_readlines(int64_t fh_ptr) noexcept {
    auto* h = reinterpret_cast<FileHandle*>(fh_ptr);
    int64_t cap = 16, len = 0; int64_t* buf = new int64_t[16];
    if (h && !h->closed && (h->fp || h->is_mem)) {
        while (true) {
            int64_t ln = gsl_bridge_file_readline(fh_ptr);
            if (gsl_bridge_len_str(ln) == 0) break;
            if (len >= cap) { int64_t* nb = new int64_t[cap * 2]; std::memcpy(nb, buf, len * 8); delete[] buf; buf = nb; cap *= 2; }
            buf[len++] = ln;
        }
    }
    return reinterpret_cast<int64_t>(list_alloc().alloc_list(len, cap, buf, TY_STR));
}
inline int64_t gsl_bridge_file_writelines(int64_t fh_ptr, int64_t list_ptr) noexcept {
    auto* lo = reinterpret_cast<ListObj*>(list_ptr);
    if (lo) for (int64_t i = 0; i < lo->len; ++i) {
        if (lo->elem_type == TY_STR8) gsl_bridge_file_write(fh_ptr, gsl_bridge_str8_to_str(static_cast<uint64_t>(lo->data[i])));
        else gsl_bridge_file_write(fh_ptr, lo->data[i]);
    }
    return 0;
}
inline int64_t gsl_bridge_file_getvalue(int64_t fh_ptr) noexcept {
    auto* h = reinterpret_cast<FileHandle*>(fh_ptr);
    return (h && h->is_mem) ? alloc_str_bytes(h->mem.data(), static_cast<int64_t>(h->mem.size())) : alloc_str_bytes(nullptr, 0);
}
inline int64_t gsl_bridge_file_seek(int64_t fh_ptr, int64_t off) noexcept {
    auto* h = reinterpret_cast<FileHandle*>(fh_ptr); if (!h || h->closed) return 0;
    if (h->is_mem) { h->mpos = static_cast<size_t>(std::max<int64_t>(0, off)); return static_cast<int64_t>(h->mpos); }
    if (h->fp) { std::fseek(h->fp, static_cast<long>(off), SEEK_SET); return std::ftell(h->fp); }
    return 0;
}
} // extern "C"

namespace FileFeature {

inline Val method(IrEmitter& E, Val obj, std::string_view mname, const std::vector<Val>& args, int ts = -1) {
    if (mname == "read")       return E.call_c2(&gsl_bridge_file_read, obj, args.empty() ? Val{0, true, -1} : args[0], TY_STR, ts);
    if (mname == "readline")   return E.call_c1(&gsl_bridge_file_readline, obj, TY_STR, ts);
    if (mname == "readlines")  return E.call_c1(&gsl_bridge_file_readlines, obj, TY_LIST, ts);
    if (mname == "write" && !args.empty())      return E.call_c2(&gsl_bridge_file_write, obj, StrFeature::promote(E, args[0]), TY_INT, ts);
    if (mname == "writelines" && !args.empty()) return E.call_c2(&gsl_bridge_file_writelines, obj, args[0], TY_NONE);
    if (mname == "getvalue")   return E.call_c1(&gsl_bridge_file_getvalue, obj, TY_STR, ts);
    if (mname == "seek")       return E.call_c2(&gsl_bridge_file_seek, obj, args.empty() ? Val{0, true, 0} : args[0], TY_INT, ts);
    if (mname == "close" || mname == "__exit__") return E.call_c1(&gsl_bridge_file_close, obj, TY_NONE);
    if (mname == "flush")      return E.call_c1(&gsl_bridge_file_flush, obj, TY_NONE);
    if (mname == "__enter__")  return obj;
    return Val{0, true, 0};
}

} // namespace FileFeature
} // namespace Geemeth