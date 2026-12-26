#pragma once
#include "registry.hpp"

namespace Geemeth {
namespace TypingLib {
inline constexpr std::string_view SYMS[] = {
    "Any","List","Dict","Set","Tuple","Optional","Union","Callable","Sequence",
    "Mapping","Iterable","Iterator","TypeVar","Generic","Protocol","Literal",
    "Final","ClassVar","Type","TYPE_CHECKING","cast","overload"
};
inline bool get_const(std::string_view s, Val& out) noexcept {
    if (s == "TYPE_CHECKING") { out = Val{0,true,0,-1,TY_BOOL,true}; return true; }
    for (auto sym : SYMS) if (sym == s) { out = Val{0,true,0,-1,TY_INT}; return true; }
    return false;
}
inline Val emit_call(IrEmitter&, std::string_view fn, const std::vector<Val>& a, int, bool) {
    return (fn == "cast" && a.size() >= 2) ? a[1] : Val{0, true, 0, -1, TY_INT};
}
GSL_REG_LIB("typing", nullptr)
}
}