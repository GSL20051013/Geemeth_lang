#include <bit>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>

#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#elif defined(_WIN32)
#include <io.h>
#endif

struct alignas(8) data {
    uint64_t value{};

    constexpr data() noexcept = default;
    constexpr data(uint64_t v) noexcept : value(v) {}

    constexpr uint64_t raw() const noexcept { return value; }
    constexpr const char* as_chars() const noexcept { return reinterpret_cast<const char*>(&value); }

    constexpr bool operator==(const data& o) const noexcept { return value == o.value; }
    constexpr bool operator!=(const data& o) const noexcept { return value != o.value; }

    constexpr uint64_t get_bits(int start, int count) const noexcept {
        uint64_t mask  = (count >= 64) ? ~0ULL : ((1ULL << count) - 1);
        return (value >> start) & mask;
    }

    constexpr void set_bits(int start, int count, uint64_t val) noexcept {
        uint64_t mask = (count >= 64) ? ~0ULL : ((1ULL << count) - 1);
        value = (value & ~(mask << start)) | ((val & mask) << start);
    }
};

#include <cstddef>
#include <cstring>

template <std::size_t MaxCapacity = 512>
struct alignas(8) dataarray {
    data buffer[MaxCapacity];
    std::size_t count{0};

    constexpr dataarray() noexcept = default;

    inline void load_bulk(const data* src, std::size_t size) noexcept {
        if (size > MaxCapacity) size = MaxCapacity;
        count = size;
        std::memcpy(buffer, src, size * sizeof(data));
    }
    
    constexpr data& operator[](std::size_t idx) noexcept { return buffer[idx]; }
    constexpr const data& operator[](std::size_t idx) const noexcept { return buffer[idx]; }

    constexpr data* data_ptr() noexcept { return buffer; }
    constexpr const data* data_ptr() const noexcept { return buffer; }
    constexpr std::size_t size() const noexcept { return count; }
    constexpr void clear() noexcept { count = 0; }
};


namespace builtin {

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

    inline void write(const char* s) noexcept { write(std::string_view{s}); }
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
    std::size_t pos = 0;
    std::size_t len = 0;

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

    inline std::string read_line() {
        std::string line;
        int c = next_char();
        while (c != -1 && c != '\n') {
            line.push_back(static_cast<char>(c));
            c = next_char();
        }
        if (!line.empty() && line.back() == '\r') line.pop_back();
        return line;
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

inline std::string input(std::string_view prompt = {}) {
    if (!prompt.empty()) {
        writer().write(prompt);
        writer().flush();
    }
    return reader().read_line();
}

}

namespace string {

namespace shortstring {

    constexpr data from(std::string_view sv) noexcept {
        data d;
        for (std::size_t i = 0; i < sv.size() && i < 8; ++i) {
            d.set_bits(static_cast<int>(i * 8), 8, static_cast<uint8_t>(sv[i]));
        }
        return d;
    }

    constexpr std::string_view view(const data& d) noexcept {
        const char* p = d.as_chars();
        std::size_t len = 0;
        while (len < 8 && p[len] != '\0') ++len;
        return {p, len};
    }

    inline void print(const data& d) noexcept {
        builtin::writer().write(view(d));
        builtin::writer().put_nl();
    }

}

namespace namestring {

    constexpr data from(std::string_view sv) noexcept {
        data d;
        for (std::size_t i = 0; i < sv.size() && i < 10; ++i) {
            uint64_t code = (sv[i] == '_') ? 27ULL : static_cast<uint64_t>(sv[i] - 'a' + 1);
            d.set_bits(static_cast<int>(i * 5), 5, code);
        }
        return d;
    }

    inline std::string funcview(data d) {
        std::string out;
        out.reserve(10);
        for (int i = 0; i < 10; ++i) {
            uint64_t code = d.get_bits(i * 5, 5);
            if (code == 0) break;
            out.push_back(code == 27 ? '_' : static_cast<char>('a' + code - 1));
        }
        return out;
    }

    inline std::string clsview(data d) {
        char buf[10]{};
        int len = 0;
        for (; len < 10; ++len) {
            uint64_t code = d.get_bits(len * 5, 5);
            if (code == 0) break;
            buf[len] = (code == 27) ? '_' : static_cast<char>('a' + code - 1);
        }

        std::string out;
        out.reserve(len);
        bool cap_next = true;

        for (int i = 0; i < len; ++i) {
            if (buf[i] != '_') {
                out.push_back(cap_next ? static_cast<char>(buf[i] - 'a' + 'A') : buf[i]);
                cap_next = false;
                continue;
            }

            int j = i;
            while (j < len && buf[j] == '_') ++j;
            int cnt = j - i;

            if (i == 0 || j == len) {
                out.append(cnt, '_');
            } else {
                out.append(cnt - 1, '_');
            }

            cap_next = true;
            i = j - 1;
        }
        return out;
    }

}
}


namespace id {

namespace funcid {

    constexpr data make(data name, uint8_t param_no = 0, uint8_t return_type = 0) noexcept {
        data d;
        d.set_bits(0, 50, name.get_bits(0, 50));
        d.set_bits(50, 6, param_no & 0x3F);
        d.set_bits(56, 8, return_type);
        return d;
    }

    constexpr uint8_t param_no(data d) noexcept { return static_cast<uint8_t>(d.get_bits(50, 6)); }
    constexpr uint8_t return_type(data d) noexcept { return static_cast<uint8_t>(d.get_bits(56, 8)); }

    inline std::string view(data d) {
        data name_only;
        name_only.set_bits(0, 50, d.get_bits(0, 50));
        return string::namestring::funcview(name_only);
    }

} 
}

namespace view {

    namespace i64 {
        constexpr int64_t get(data d) noexcept { return static_cast<int64_t>(d.value); }
        constexpr data set(int64_t v) noexcept { return data(static_cast<uint64_t>(v)); }
        constexpr data add(data a, data b) noexcept { return set(get(a) + get(b)); }
        inline void print(data d) noexcept { builtin::writer().write(get(d)); builtin::writer().put_nl(); }
    }

    namespace f64 {
        constexpr double get(data d) noexcept { return std::bit_cast<double>(d.value); }
        constexpr data set(double v) noexcept { return data(std::bit_cast<uint64_t>(v)); }
        constexpr data add(data a, data b) noexcept { return set(get(a) + get(b)); }
        inline void print(data d) noexcept { builtin::writer().write(get(d)); builtin::writer().put_nl(); }
    }

    namespace bool_v {
        constexpr bool get(data d) noexcept { return d.value != 0; }
        constexpr data set(bool b) noexcept { return data(b ? 1ULL : 0ULL); }
        inline void print(data d) noexcept { builtin::writer().write(get(d)); builtin::writer().put_nl(); }
    }

    namespace complex {
        constexpr int32_t real(data d) noexcept { return static_cast<int32_t>(d.get_bits(0, 32)); }
        constexpr int32_t imag(data d) noexcept { return static_cast<int32_t>(d.get_bits(32, 32)); }
        constexpr data pack(int32_t r, int32_t i) noexcept {
            data d;
            d.set_bits(0, 32, static_cast<uint32_t>(r));
            d.set_bits(32, 32, static_cast<uint32_t>(i));
            return d;
        }
        inline void print(data d) noexcept {
            auto& w = builtin::writer();
            w.put_char('(');
            w.write(static_cast<int64_t>(real(d)));
            if (imag(d) >= 0) w.put_char('+');
            w.write(static_cast<int64_t>(imag(d)));
            w.write("i)\n");
        }
    }

    namespace shortintpack {
        constexpr int8_t get(data d, int idx) noexcept { return static_cast<int8_t>(d.get_bits(idx * 8, 8)); }
        constexpr void set(data& d, int idx, int8_t v) noexcept { d.set_bits(idx * 8, 8, static_cast<uint8_t>(v)); }
        inline void print(data d) noexcept {
            auto& w = builtin::writer();
            w.put_char('[');
            bool first = true;
            for (int i = 0; i < 8; ++i) {
                int8_t val = get(d, i);
                if (val == INT8_MIN) break;
                if (!first) w.write(", ");
                first = false;
                w.write(static_cast<int64_t>(val));
            }
            w.write("]\n");
        }
    }

}

namespace builtin {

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

    inline void set(data key, data val) {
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

    inline data get(data key) const noexcept {
        uint64_t k = key.raw();
        if (k == 0) [[unlikely]] return data(has_zero ? zero_val : 0);
        std::size_t mask = cap - 1;
        std::size_t pos = static_cast<std::size_t>(hash64(k) & mask);
        while (true) {
            uint64_t tk = table[pos].key;
            if (tk == k || tk == 0) return data(table[pos].val);
            pos = (pos + 1) & mask;
        }
    }
};

inline flatmap& globals() {
    static flatmap instance;
    return instance;
}

}

#define OP_HALT       0
#define JMP           1
#define JMP_FALSE     2
#define PUSH_VAL      8
#define POP_VAL       9
#define ASSIGN_VAR    10
#define LOAD_VAR      11
#define STORE_VAR     12
#define ADD_I64       15
#define SUB_I64       16
#define MUL_I64       17
#define PRINT_I64     34
#define PRINT_STR8    37

namespace vm {

int run(const uint8_t* base_byte, const data* base_data) {
    const uint8_t* byte = base_byte;
    const data* dp = base_data;

    data stack[4096];
    data* sp = stack;

    while (true) {
        switch (*byte++) {
        case OP_HALT:
            builtin::writer().flush();
            return 0;

        case JMP: {
            uint64_t target = (dp++)->raw();
            byte = base_byte + (target >> 32);
            dp   = base_data + static_cast<uint32_t>(target);
            break;
        }

        case JMP_FALSE: {
            uint64_t target = (dp++)->raw();
            if ((--sp)->raw() == 0) {
                byte = base_byte + (target >> 32);
                dp   = base_data + static_cast<uint32_t>(target);
            }
            break;
        }

        case PUSH_VAL:
            *sp++ = *dp++;
            break;

        case POP_VAL:
            --sp;
            break;

        case ASSIGN_VAR: {
            data key = *dp++;
            data val = *dp++;
            builtin::globals().set(key, val);
            break;
        }

        case LOAD_VAR:
            *sp++ = builtin::globals().get(*dp++);
            break;

        case STORE_VAR:
            builtin::globals().set(*dp++, *--sp);
            break;

        case ADD_I64: {
            data b = *--sp;
            data a = sp[-1];
            sp[-1] = view::i64::add(a, b);
            break;
        }

        case SUB_I64: {
            int64_t b = view::i64::get(*--sp);
            int64_t a = view::i64::get(sp[-1]);
            sp[-1] = view::i64::set(a - b);
            break;
        }

        case MUL_I64: {
            int64_t b = view::i64::get(*--sp);
            int64_t a = view::i64::get(sp[-1]);
            sp[-1] = view::i64::set(a * b);
            break;
        }

        case PRINT_I64:
            view::i64::print(*--sp);
            break;

        case PRINT_STR8:
            string::shortstring::print(*--sp);
            break;

        default:
            return 1;
        }
    }
}

}


int main() {
    data var_name = string::shortstring::from("number1");
    data fn_name  = string::namestring::from("my_func");
    data my_fn    = id::funcid::make(fn_name, 2, 1);

    builtin::print("ShortString view:", string::shortstring::view(var_name));
    builtin::print("FuncID snake view:", id::funcid::view(my_fn));
    builtin::print("Namestring class view:", string::namestring::clsview(fn_name));

    data raw_cpx = view::complex::pack(5, -7);
    builtin::print("Complex number view:");
    view::complex::print(raw_cpx);

    data k_number1 = string::shortstring::from("number1");
    data k_mynum   = string::shortstring::from("mynum");

    const uint8_t byte_code[] = {
        ASSIGN_VAR,
        LOAD_VAR,
        PUSH_VAL,
        ADD_I64,
        STORE_VAR,
        LOAD_VAR,
        PRINT_I64,
        OP_HALT
    };

    const data data_pool[] = {
        k_number1,
        view::i64::set(45),
        k_number1,
        view::i64::set(1),
        k_mynum,
        k_mynum
    };

    builtin::print("Running VM program:");
    int exit_code = vm::run(byte_code, data_pool);

    return exit_code;
}