#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace Geemeth {

enum FieldKind : uint8_t { FLD_WORD = 0, FLD_BIT = 1, FLD_PBIT_ARR = 2, FLD_ARR = 3 };

struct ClassField {
    std::string name;
    FieldKind   kind{FLD_WORD};
    uint8_t     slot_off{0};
    uint8_t     bit_pos{0};
    uint8_t     bit_cnt{64};
    uint8_t     arr_len{0};
    int64_t     bias{0};
};

struct ClassMethod {
    std::string name;
    size_t      func_id{0};
    int         ret_cls{-1};
};

struct ClassInfo {
    std::string name;
    uint8_t     total_slots{0};
    uint8_t     next_pack_bit{0};
    int16_t     cur_pack_slot{-1};
    uint16_t    total_struct_bits{0};
    std::vector<ClassField>  fields;
    std::vector<ClassMethod> methods;

    int find_field(const std::string& n) const noexcept {
        for (int i = 0; i < static_cast<int>(fields.size()); ++i) if (fields[i].name == n) return i;
        return -1;
    }
    int find_method(const std::string& n) const noexcept {
        for (int i = 0; i < static_cast<int>(methods.size()); ++i) if (methods[i].name == n) return i;
        return -1;
    }
};

struct Val {
    uint8_t slot{0};
    bool    is_const{false};
    int64_t imm{0};
    int     cls_idx{-1};
};

struct FuncContext {
    size_t fn_id{0};
    int    self_cls{-1};
    std::unordered_map<std::string, uint8_t> var_slots;
    std::unordered_map<std::string, int>     var_cls;
    uint8_t next_var_slot{0};
    uint8_t next_obj_slot{64};   // Frame slots 64..127 hold stack-allocated __struct__ objects
    uint8_t next_temp_slot{128}; // 128..131 = R8..R11, 132..190 = memory temps
    std::vector<uint32_t> break_stack;
};

} // namespace Geemeth