# Geemeth (`.gsl`)

A high-performance, Python-syntax compiled language powered by a custom **Copy-and-Patch x86-64 JIT compiler**, **64-byte cache-line-aligned IR (`BytecodeLine`)**, **direct GP & XMM register allocation**, and a **work-stealing multicore worker pool**.

Targets **Windows x86-64** (with SysV Linux compatibility).

---

## Build

```bash
g++ -O3 -std=c++20 geemeth.cpp -lpthread -o geemeth
```

Run a script:
```bash
./geemeth script.gsl
```

---

## Features

### 1. Pythonic Syntax & Control Flow
- Indentation-based blocks (supports multi-level `Dedent` and multi-line expressions inside `()`, `[]`, `{}`).
- `if` / `elif` / `else`, ternary expressions (`a if cond else b`), `pass`.
- `while`, `for x in range(stop)`, `for x in range(start, stop)`, `for x in range(start, stop, step)` (positive or negative step), `for x in iterable`, `for i, x in enumerate(seq)`, `break`, `continue`.
- Explicit parallel loops: `pfor i in range(...)` plus automatic parallelization of safe `for` loops.
- `if __name__ == "__main__":` support (`__name__` is `"__main__"` for entry scripts, module name for imports).

### 2. Functions & Calling Convention
- `def` with recursion, optional type annotations (`x: float`, `-> float`), and **default + keyword arguments** (`def greet(name="world"): ...`, `greet(name="Geemeth")`).
- Tuple packing & unpacking (`return a, b`, `a, b = b, a`, `x, y = fn()`).

### 3. Numbers, Operators & Value-Range Optimizations
- 64-bit signed integers (`int`) and IEEE-754 64-bit floats (`float`) kept directly in GP (`R12..RDI`) and `XMM` (`xmm6..xmm15`) registers.
- Operators: `+`, `-`, `*`, `/` (true float division), `//` (integer floor division), `%`, `**` (exponentiation, right-associative), `+=`, `-=`.
- Comparisons & logic: `==`, `!=`, `<`, `<=`, `>`, `>=`, `and`, `or`, `not`, `is`, `is not`, `in`, `not in`, `True`, `False`, `None`.
- Compile-time constant folding and `[0, 2^31)` (`u31`) range tracking for branchless constant `/` and `%` fast paths (`OP_DIV_CONST_U32_FAST`, `OP_MOD_CONST_U32_FAST`, `OP_MOD_Z_JMP_FAST`, etc.).

### 4. Strings (`str8` + Chunked `str`) & f-Strings
- **Short strings (`<= 8` bytes, `TY_STR8`):** Packed directly into 64-bit registers/slots with zero heap allocation and SWAR `len()` / printing.
- **Long & dynamic strings (`> 8` bytes, `TY_STR`):** Stored as a `[byte_len]` header + array of 8-byte `uint64_t` shortstring chunks.
- Supports `+` concatenation, `==` / `!=`, `in` / `not in`, `len(s)`, indexing `s[i]` (with negative index support), slicing `s[st:en]`, character iteration (`for ch in s:`), `str(x)`, `ord(c)`, `chr(n)`, and **f-strings** (`f"hello {name}, {x + 1}"`).

### 5. Lists & Comprehensions
- Dynamic `ListObj` (`[1, 2, 3]`, `[0] * n`, `list()`).
- Indexing `nums[i]`, negative indexing `nums[-1]`, slicing `nums[st:en]`, `in` / `not in`, `len(nums)`.
- List methods: `.append(x)`, `.pop([i])`, `.clear()`, `.extend(other)`, `.insert(i, x)`, `.reverse()`, `.count(x)`, `.index(x)`.
- List comprehensions: `[expr for x in iter]` and `[expr for x in iter if cond]`.
- Out-of-line bounds checking (`IndexError` warning without crashing), elided automatically in proven-safe `for i in range(len(arr)):` loops.

### 6. Dictionaries (`dict`)
- Literal syntax `{}` and `{k: v, ...}`, `dict()`, `d[k]`, `d[k] = v`, `d[k] += v`, `k in d`, `len(d)`, `for k in d:`, `d.get(k, default)`, `d.pop(k)`, `d.keys()`.
- **Register/Stack Unrolling:** Non-escaping dicts with `<= 8` constant keys unroll directly into local GP/XMM registers or frame slots (zero hashing, zero heap allocation).
- **FlatMap Fallback:** Dynamic, escaping, or larger dicts use a cache-friendly open-addressing `FlatMap` (`Slot{key, val}`, `has_zero` sidecar, backward-shift deletion, `-0.0` canonicalization).

### 7. Classes, Inheritance & Bit-Packed `__struct__`
- Standard Python classes (`class Foo:`, `def __init__(self, ...):`, methods, `self.x += 1`, chained `a.b.c`, dynamic attribute `FlatMap` fallback, heap-allocated via `thread_local` pool so objects survive `return` and loops).
- Single inheritance (`class Child(Parent):`) and `super().method(...)`.
- High-density **`__struct__`** bit-packed structs (`bool`, `int[min:A, max:B]`, `list[int[min:A, max:B], len:N]`) with biased integer packing and `RDX`-indirect bitfield stencils.

### 8. Module System (`import`)
- Built-in native modules:
  - `math`: `sqrt`, `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2`, `log`, `log10`, `exp`, `pow`, `floor`, `ceil`, `fabs`, `pi`, `e`, `tau`
  - `time`: `time`, `perf_counter`, `sleep`
  - `random`: `random`, `randint`, `seed`
  - `sys`: `exit`
- User `.gsl` file imports: `import mod`, `import mod as m`, `from mod import a, b`, `from mod import *`.

### 9. Built-ins & Diagnostics
- `print(..., end=...)`, `input()` (returns `str`), `int()`, `float()`, `str()`, `bool()`, `len()`, `abs()`, `min()`, `max()`, `sum()`, `round()`, `ord()`, `chr()`, `sqrt()`, `pow()`, `enumerate()`.
- Non-crashing JIT/runtime warnings for `NameError`, `IndexError`, `KeyError`, `ZeroDivisionError`, `AttributeError`, `ValueError`, and `ModuleNotFoundError`.
