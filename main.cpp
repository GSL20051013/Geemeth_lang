#include <bit>
#include <cstdint>
#include <string>
#include <string_view>

namespace string {

struct alignas(8) shortstring {
    char text[8]{};

    constexpr shortstring() noexcept = default;

    constexpr shortstring(std::string_view sv) noexcept {
        for (std::size_t i = 0; i < sv.size() && i < 8; ++i) {
            text[i] = sv[i];
        }
    }

    constexpr uint64_t raw() const noexcept {
        return std::bit_cast<uint64_t>(*this);
    }

    constexpr bool operator==(const shortstring& other) const noexcept {
        return raw() == other.raw();
    }

    constexpr std::string_view view() const noexcept {
        std::size_t len = 0;
        while (len < 8 && text[len] != '\0') ++len;
        return {text, len};
    }
};

struct alignas(8) namestring {
    uint64_t data{};

    constexpr namestring() noexcept = default;

    constexpr namestring(std::string_view sv) noexcept {
        for (std::size_t i = 0; i < sv.size() && i < 10; ++i) {
            uint64_t code = (sv[i] == '_') ? 27ULL : static_cast<uint64_t>(sv[i] - 'a' + 1);
            data |= (code << (i * 5));
        }
    }

    constexpr uint64_t raw() const noexcept { return data; }

    constexpr bool operator==(const namestring& other) const noexcept {
        return data == other.data;
    }

    constexpr std::string funcview() const {
        std::string out;
        out.reserve(10);
        for (int i = 0; i < 10; ++i) {
            uint64_t code = (data >> (i * 5)) & 0x1FULL;
            if (code == 0) break;
            out.push_back(code == 27 ? '_' : static_cast<char>('a' + code - 1));
        }
        return out;
    }

    constexpr std::string clsview() const {
        char buf[10]{};
        int len = 0;
        for (; len < 10; ++len) {
            uint64_t code = (data >> (len * 5)) & 0x1FULL;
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
};
}

namespace id {

struct alignas(8) funcid {
    static constexpr uint64_t NAME_MASK = (1ULL << 50) - 1;

    uint64_t data{};

    constexpr funcid() noexcept = default;

    constexpr funcid(string::namestring name, uint8_t param_no = 0, uint8_t return_type = 0) noexcept
        : data(name.raw()
             | (static_cast<uint64_t>(param_no & 0x3F) << 50)
             | (static_cast<uint64_t>(return_type) << 56)) {}

    constexpr uint64_t raw() const noexcept { return data; }

    constexpr uint8_t param_no() const noexcept {
        return static_cast<uint8_t>((data >> 50) & 0x3FULL);
    }

    constexpr uint8_t return_type() const noexcept {
        return static_cast<uint8_t>(data >> 56);
    }

    constexpr bool operator==(const funcid& other) const noexcept {
        return data == other.data;
    }

    constexpr std::string view() const {
        string::namestring ns;
        ns.data = data & NAME_MASK;
        return ns.funcview();
    }
};

}