#pragma once
#include "../jit/ctx.hpp"

namespace Geemeth {

extern "C" {
inline int64_t gsl_bridge_alloc_obj(int64_t slots) noexcept {
    return reinterpret_cast<int64_t>(alloc_obj_mem(static_cast<size_t>(slots < 1 ? 1 : slots)));
}
inline int64_t gsl_bridge_obj_get_dyn(int64_t obj, int64_t id) noexcept {
    if (!obj) return 0;
    auto* m = reinterpret_cast<FlatMap*>(reinterpret_cast<int64_t*>(obj)[0]);
    uint64_t out = 0; return (m && m->try_get(static_cast<uint64_t>(id), out)) ? static_cast<int64_t>(out) : 0;
}
inline int64_t gsl_bridge_obj_set_dyn(int64_t obj, int64_t id, int64_t val) noexcept {
    if (!obj) return val;
    int64_t* mem = reinterpret_cast<int64_t*>(obj);
    auto* m = reinterpret_cast<FlatMap*>(mem[0]);
    if (!m) { m = dict_alloc().alloc_map(false); mem[0] = reinterpret_cast<int64_t>(m); }
    m->set(static_cast<uint64_t>(id), static_cast<uint64_t>(val)); return val;
}
} // extern "C"

namespace OopFeature {

inline int64_t attr_id(CompilerState& S, std::string_view n) {
    if (int64_t* p = S.attr_ids.find_ptr(n)) return *p;
    int64_t id = S.next_attr_id++; S.attr_ids[n] = id; return id;
}

inline Val bias_shift(IrEmitter& E, Val v, int64_t delta, ValType ty = TY_INT) {
    if (!delta) { v.type = ty; return v; }
    if (v.is_const) return Val{0, true, v.imm + delta, -1, ty};
    uint8_t d = E.alloc_temp(), vh = E.as_hw(v, 0), dh = E.dst_hw(d, 0);
    if (dh != vh) E.emit(OP_MOV_RR, dh, vh);
    if (delta >= -128 && delta <= 127) E.emit(OP_ADD_RI8, dh, static_cast<uint8_t>(static_cast<int8_t>(delta)));
    else E.emit(OP_ADD_RI32, dh, static_cast<uint32_t>(static_cast<int32_t>(delta)));
    E.commit_dst(d, dh); return Val{d, false, 0, -1, ty};
}
inline Val bias_sub(IrEmitter& E, Val v, int64_t b) { return bias_shift(E, v, -b); }
inline Val bias_add(IrEmitter& E, Val v, int64_t b, ValType ty = TY_INT) { return bias_shift(E, v, b, ty); }

inline int64_t parse_sint(CompilerState& S) { bool n = S.match(Tok::Minus); int64_t v = S.advance().val; return n ? -v : v; }

inline void parse_struct_spec(CompilerState& S, uint8_t& eb, int64_t& bias, uint8_t& alen) {
    eb = 64; bias = 0; alen = 0; Token t = S.advance();
    if (t.type == Tok::Ident && t.text == "list") {
        S.match(Tok::LBracket); uint8_t dl = 0; parse_struct_spec(S, eb, bias, dl);
        S.match(Tok::Comma); S.advance(); S.match(Tok::Colon); alen = static_cast<uint8_t>(S.advance().val);
        S.match(Tok::RBracket); return;
    }
    if (t.type == Tok::Ident && t.text == "bool") { eb = 1; return; }
    if (t.type == Tok::IntCast || (t.type == Tok::Ident && t.text == "int")) {
        if (S.match(Tok::LBracket)) {
            int64_t mn = 0, mx = 0;
            while (S.peek().type != Tok::RBracket && S.peek().type != Tok::Eof) {
                std::string_view k = S.advance().text; S.match(Tok::Colon); int64_t v = parse_sint(S);
                if (k == "min") mn = v; else if (k == "max") mx = v;
                S.match(Tok::Comma);
            }
            S.match(Tok::RBracket);
            uint64_t span = static_cast<uint64_t>(mx - mn) + 1ULL;
            eb = static_cast<uint8_t>(std::bit_width(span > 1 ? span - 1 : 1)); bias = mn;
        }
    }
}

inline void compile_struct(CompilerState& S, int ci_idx) {
    S.advance(); S.advance(); S.match(Tok::LParen);
    while (S.peek().type != Tok::RParen && S.peek().type != Tok::Eof) S.advance();
    S.match(Tok::RParen); S.match(Tok::Colon); S.skip_newlines();
    if (!S.match(Tok::Indent)) return;
    ClassInfo& ci = S.classes[ci_idx]; ci.is_struct = true; ci.total_slots = 0;
    while (S.peek().type != Tok::Dedent && S.peek().type != Tok::Eof) {
        if (S.peek().type == Tok::Newline) { S.advance(); continue; }
        if (S.match(Tok::Pass)) { S.skip_newlines(); continue; }
        S.advance(); S.match(Tok::Dot); std::string fn(S.advance().text); S.match(Tok::Colon);
        uint8_t eb = 64, alen = 0; int64_t bias = 0; parse_struct_spec(S, eb, bias, alen);
        uint16_t nb = alen > 0 ? static_cast<uint16_t>(eb * alen) : eb;
        ClassField f{}; f.name = std::move(fn); f.arr_len = alen; f.bias = bias;
        if (nb <= 64) {
            if (ci.cur_pack_slot < 0 || ci.next_pack_bit + nb > 64) { ci.cur_pack_slot = ci.total_slots++; ci.next_pack_bit = 0; }
            f.kind = alen > 0 ? FLD_PBIT_ARR : FLD_BIT; f.slot_off = static_cast<uint8_t>(ci.cur_pack_slot);
            f.bit_pos = ci.next_pack_bit; f.bit_cnt = eb;
            ci.next_pack_bit += static_cast<uint8_t>(nb); ci.total_struct_bits += nb;
        } else {
            f.kind = alen > 0 ? FLD_ARR : FLD_WORD; f.slot_off = ci.total_slots;
            ci.total_slots += (alen > 0 ? alen : 1);
        }
        ci.fields.push_back(std::move(f)); S.skip_newlines();
    }
    S.match(Tok::Dedent);
}

inline ClassField& get_or_add_field(CompilerState& S, int ci, std::string_view fn) {
    int fi = S.classes[ci].find_field(fn); if (fi >= 0) return S.classes[ci].fields[fi];
    ClassField f{}; f.name = std::string(fn); f.kind = FLD_WORD; f.slot_off = S.classes[ci].total_slots++;
    S.classes[ci].fields.push_back(std::move(f)); return S.classes[ci].fields.back();
}

inline void compile_class(IrEmitter& E) {
    auto& S = E.S; S.advance(); std::string cname(S.advance().text); int pi = -1;
    if (S.match(Tok::LParen)) {
        if (S.peek().type == Tok::Ident) pi = E.find_class(S.advance().text);
        while (S.peek().type != Tok::RParen && S.peek().type != Tok::Eof) S.advance();
        S.match(Tok::RParen);
    }
    S.match(Tok::Colon);
    int ci_idx = static_cast<int>(S.classes.size());
    ClassInfo ci; ci.name = cname; ci.parent_cls = pi;
    if (pi >= 0) { ci.total_slots = S.classes[pi].total_slots; ci.fields = S.classes[pi].fields; ci.methods = S.classes[pi].methods; }
    S.classes.push_back(std::move(ci)); S.class_aliases[cname] = ci_idx; S.skip_newlines();
    if (S.match(Tok::Indent)) {
        if (S.peek().type != Tok::Def || S.peek(1).text != "__struct__") {
            size_t i = S.cur; int d = 1;
            while (i < S.toks.size() && d > 0) {
                if (S.toks[i].type == Tok::Indent) ++d; else if (S.toks[i].type == Tok::Dedent) --d;
                else if (S.toks[i].type == Tok::Ident && S.toks[i].text == "self" && i + 3 < S.toks.size() &&
                         S.toks[i+1].type == Tok::Dot && S.toks[i+2].type == Tok::Ident &&
                         (S.toks[i+3].type == Tok::Assign || S.toks[i+3].type == Tok::PlusAssign || S.toks[i+3].type == Tok::MinusAssign))
                    get_or_add_field(S, ci_idx, S.toks[i+2].text);
                ++i;
            }
        }while (S.peek().type != Tok::Dedent && S.peek().type != Tok::Eof) {
            if (S.peek().type == Tok::Newline) { S.advance(); continue; }
            if (S.peek().type == Tok::Def) { if (S.peek(1).text == "__struct__") compile_struct(S, ci_idx); else S.cb_def(S, ci_idx); }
            else if (S.peek().type == Tok::Ident && S.peek(1).type == Tok::Assign) {
                std::string aname(S.advance().text); S.advance();
                Val av = S.cb_expr(S, -1, false);
                if (!av.is_const) {
                    uint8_t hs = E.alloc_hidden(); E.store_val(hs, av);
                    av = Val{hs, false, 0, av.cls_idx, av.type, av.u31, av.is_xmm};
                }
                S.classes[ci_idx].class_attrs[aname] = av;
                get_or_add_field(S, ci_idx, aname).val_type = av.type;
            }
            else S.advance();
        }
    }
}
inline void set_attr(IrEmitter& E, Val obj, std::string_view mem, Val rhs);
inline Val instantiate(IrEmitter& E, int ci, const std::vector<Val>& pos, const std::vector<std::pair<std::string, Val>>& kw, int ts = -1) {
    auto& S = E.S; Val obj;
    if (S.classes[ci].is_struct) {
        uint8_t base = S.ctx().next_obj_slot; S.ctx().next_obj_slot += std::max<uint8_t>(1, S.classes[ci].total_slots);
        uint8_t dst = (ts >= 0) ? static_cast<uint8_t>(ts) : E.alloc_temp(), dh = E.dst_hw(dst, 0);
        E.emit(OP_LEA_FRAME, dh, base); E.commit_dst(dst, dh); obj = Val{dst, false, 0, ci, TY_INT};
    } else obj = E.call_c1(&gsl_bridge_alloc_obj, Val{0, true, std::max<uint8_t>(1, S.classes[ci].total_slots)}, TY_INT, ts, false, ci);
    S.classes[ci].class_attrs.for_each([&](std::string_view k, const Val& v) { set_attr(E, obj, k, v); });
    int im = S.classes[ci].find_method("__init__");
    if (im >= 0 && S.engine_ptr) {
        std::vector<Val> full{obj}; full.insert(full.end(), pos.begin(), pos.end());
        S.cb_call_fid(S, S.classes[ci].methods[im].func_id, full, kw, -1, false, -1, TY_NONE);
    }
    return obj;
}

inline Val get_attr(IrEmitter& E, Val obj, std::string_view mem, int ts = -1) {
    auto& S = E.S;
    if (obj.cls_idx >= 0) {
        int fi = S.classes[obj.cls_idx].find_field(mem);
        if (fi >= 0) {
            const auto& fld = S.classes[obj.cls_idx].fields[fi];
            uint8_t dst = ts >= 0 ? static_cast<uint8_t>(ts) : E.alloc_temp(), ph = E.as_hw(obj, 0), dh = E.dst_hw(dst, 0);
            if (fld.kind == FLD_BIT) { uint64_t m = fld.bit_cnt >= 64 ? ~0ULL : ((1ULL << fld.bit_cnt) - 1ULL); E.emit(OP_GET_BIT_CONST, dh, ph, fld.slot_off, fld.bit_pos, m); }
            else E.emit(OP_LOAD_PTR_OFF, dh, ph, fld.slot_off);
            if (fld.val_type == TY_FLOAT) { uint8_t dx = E.alloc_xtemp(); E.emit(OP_GP2X, dx, dh); return Val{dx, false, 0, -1, TY_FLOAT, false, true}; }
            E.commit_dst(dst, dh); return bias_add(E, Val{dst, false, 0, -1}, fld.bias, fld.val_type);
        }
    }
    return E.call_c2(&gsl_bridge_obj_get_dyn, obj, Val{0, true, attr_id(S, mem)}, TY_INT, ts);
}

inline void set_attr(IrEmitter& E, Val obj, std::string_view mem, Val rhs) {
    auto& S = E.S;
    if (obj.cls_idx >= 0) {
        auto& fld = get_or_add_field(S, obj.cls_idx, mem); fld.val_type = rhs.type;
        Val bv = bias_sub(E, rhs, fld.bias); uint8_t ph = E.as_hw(obj, 0), vh = E.as_hw(bv, 1);
        if (fld.kind == FLD_BIT) { uint64_t m = fld.bit_cnt >= 64 ? ~0ULL : ((1ULL << fld.bit_cnt) - 1ULL); E.emit(OP_SET_BIT_CONST, ph, fld.slot_off, fld.bit_pos, m, vh); }
        else E.emit(OP_STORE_PTR_OFF, ph, fld.slot_off, vh);
        return;
    }
    E.call_c3(&gsl_bridge_obj_set_dyn, obj, Val{0, true, attr_id(S, mem)}, rhs, TY_NONE);
}

inline bool try_binop(IrEmitter& E, Val lhs, Tok op, Val rhs, int ts, bool tx, Val& out) {
    if (GSL_LIKELY(lhs.cls_idx < 0 && rhs.cls_idx < 0)) return false;
    std::string_view m, rm;
    switch (op) {
    case Tok::Plus:     m="__add__";      rm="__radd__";      break; case Tok::Minus:    m="__sub__";      rm="__rsub__";      break;
    case Tok::Star:     m="__mul__";      rm="__rmul__";      break; case Tok::Slash:    m="__truediv__";  rm="__rtruediv__";  break;
    case Tok::FloorDiv: m="__floordiv__"; rm="__rfloordiv__"; break; case Tok::Percent:  m="__mod__";      rm="__rmod__";      break;
    case Tok::Pow:      m="__pow__";      rm="__rpow__";      break; case Tok::BitAnd:   m="__and__";      rm="__rand__";      break;
    case Tok::BitOr:    m="__or__";       rm="__ror__";       break; case Tok::BitXor:   m="__xor__";      rm="__rxor__";      break;
    case Tok::Shl:      m="__lshift__";   rm="__rlshift__";   break; case Tok::Shr:      m="__rshift__";   rm="__rrshift__";   break;
    default: return false;
    }
    if (lhs.cls_idx >= 0) if (int mi = E.S.classes[lhs.cls_idx].find_method(m); mi >= 0) {
        const auto& md = E.S.classes[lhs.cls_idx].methods[mi];
        out = E.S.cb_call_fid(E.S, md.func_id, {lhs, rhs}, {}, ts, tx, md.ret_cls, md.ret_type); return true;
    }
    if (rhs.cls_idx >= 0) if (int mi = E.S.classes[rhs.cls_idx].find_method(rm); mi >= 0) {
        const auto& md = E.S.classes[rhs.cls_idx].methods[mi];
        out = E.S.cb_call_fid(E.S, md.func_id, {rhs, lhs}, {}, ts, tx, md.ret_cls, md.ret_type); return true;
    }
    return false;
}

inline bool try_cmp(IrEmitter& E, Val lhs, Tok op, Val rhs, int ts, Val& out) {
    if (GSL_LIKELY(lhs.cls_idx < 0)) return false;
    std::string_view m = (op==Tok::Eq)?"__eq__":(op==Tok::Ne)?"__ne__":(op==Tok::Lt)?"__lt__":(op==Tok::Le)?"__le__":(op==Tok::Gt)?"__gt__":(op==Tok::Ge)?"__ge__":"";
    if (m.empty()) return false;
    int mi = E.S.classes[lhs.cls_idx].find_method(m); if (mi < 0) return false;
    out = E.S.cb_call_fid(E.S, E.S.classes[lhs.cls_idx].methods[mi].func_id, {lhs, rhs}, {}, ts, false, -1, TY_BOOL);
    return true;
}

inline bool try_unary(IrEmitter& E, Val v, std::string_view mname, int ts, bool tx, Val& out) {
    if (GSL_LIKELY(v.cls_idx < 0)) return false;
    int mi = E.S.classes[v.cls_idx].find_method(mname); if (mi < 0) return false;
    const auto& md = E.S.classes[v.cls_idx].methods[mi];
    out = E.S.cb_call_fid(E.S, md.func_id, {v}, {}, ts, tx, md.ret_cls, md.ret_type);
    return true;
}

} // namespace OopFeature
} // namespace Geemeth
