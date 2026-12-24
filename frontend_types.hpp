#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Geemeth {

enum FieldKind : uint8_t { FLD_WORD = 0, FLD_BIT = 1, FLD_PBIT_ARR = 2, FLD_ARR = 3 };
enum ValType   : uint8_t { TY_INT = 0, TY_FLOAT = 1, TY_STR8 = 2, TY_STR = 3, TY_LIST = 4, TY_DICT = 5 };

struct ClassField {
    std::string name;
    FieldKind   kind{FLD_WORD};
    uint8_t     slot_off{0};
    uint8_t     bit_pos{0};
    uint8_t     bit_cnt{64};
    uint8_t     arr_len{0};
    int64_t     bias{0};
    ValType     val_type{TY_INT};
};

struct ClassMethod {
    std::string name;
    size_t      func_id{0};
    int         ret_cls{-1};
    ValType     ret_type{TY_INT};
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
    ValType type{TY_INT};
    bool    u31{false};
    bool    is_xmm{false};
};

struct UnrolledDictEntry {
    uint8_t slot{0};
    ValType type{TY_INT};
    bool    is_xmm{false};
    bool    present{false};
};

struct UnrolledDict {
    std::unordered_map<std::string, UnrolledDictEntry> entries;
    int64_t const_len{0};
    bool    len_known{true};
};

struct FuncContext {
    size_t fn_id{0};
    int    self_cls{-1};
    std::unordered_map<std::string, uint8_t> var_slots;
    std::unordered_map<std::string, uint8_t> xmm_var_slots;
    std::unordered_set<std::string>          var_defined;
    std::unordered_map<std::string, int>     var_cls;
    std::unordered_map<std::string, ValType> var_types;
    std::unordered_map<std::string, ValType> dict_val_types;
    std::unordered_map<std::string, ValType> dict_key_types;
    std::unordered_map<std::string, UnrolledDict> unrolled_dicts;
    std::unordered_map<std::string, std::string>  bounded_arr_var; // loop_var -> arr_name when 0 <= i < len(arr)
    std::array<bool, 192> slot_u31{};
    uint8_t next_var_slot{0};
    uint8_t min_spill_slot{7};
    uint8_t next_xmm_reg{6};
    uint8_t next_xmm_temp{3};
    uint8_t next_obj_slot{64};
    uint8_t next_temp_slot{128};
    bool    in_pfor_worker{false};
    std::vector<uint8_t>  free_var_slots;
    std::vector<uint32_t> break_stack;
    std::vector<uint32_t> continue_stack;
};

} // namespace Geemeth