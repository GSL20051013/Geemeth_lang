#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace Geemeth {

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
    std::vector<std::string>  warnings;
};

} // namespace Geemeth