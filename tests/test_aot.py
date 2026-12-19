#!/usr/bin/env python3
"""Дифференциальный тест AOT-рекомпилятора NCX (x86-64 → ARM64).

Один AOT-модуль транслирует весь .text с тестовыми функциями (включая
внутренние вызовы), после чего каждая функция прогоняется под Unicorn
(ARM64) и сравнивается с нативным результатом на хосте.
"""
import ctypes, struct, sys, subprocess
from unicorn import *
from unicorn.arm64_const import *

SO = "/tmp/libaot_host.so"
lib = ctypes.CDLL(SO)

# ——— ELF: vaddr → file offset ———
data = open(SO, "rb").read()
assert data[:4] == b"\x7fELF" and data[4] == 2
e_phoff = struct.unpack_from("<Q", data, 32)[0]
e_phentsize, e_phnum = struct.unpack_from("<HH", data, 54)
loads = []
for i in range(e_phnum):
    off = e_phoff + i * e_phentsize
    p_type = struct.unpack_from("<I", data, off)[0]
    p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_align = struct.unpack_from("<QQQQQQ", data, off + 8)
    if p_type == 1:
        loads.append((p_vaddr, p_offset, p_filesz))

def vaddr_to_off(v):
    for va, fo, fs in loads:
        if va <= v < va + fs:
            return fo + (v - va)
    raise KeyError(hex(v))

# ——— символы ———
nm = subprocess.run(["nm", "-S", "--defined-only", SO], capture_output=True, text=True).stdout
fns = {}        # экспортируемые fn_* (для тестов)
allfns = []     # все T/t-символы в диапазоне (включая статические)
for line in nm.splitlines():
    p = line.split()
    if len(p) == 4 and p[2] in ("T", "t"):
        addr, size, name = int(p[0], 16), int(p[1], 16), p[3]
        allfns.append((addr, size, name))
        if name.startswith("fn_"):
            fns[name] = (addr, size)
allfns.sort()
# диапазон только тестовых функций (+ статические хелперы между ними)
_fnaddrs = [a for a, s, n in allfns if n.startswith("fn_")]
LO, HI = min(_fnaddrs), max(a + s for a, s, n in allfns if n.startswith("fn_"))
allfns = [(a, s, n) for a, s, n in allfns
          if LO <= a < HI and ".localalias" not in n
          and not n.startswith("shim_")]

# ——— AOT shim API ———
lib.shim_create.restype = ctypes.c_void_p
lib.shim_create.argtypes = [ctypes.c_int]
lib.shim_translate.restype = ctypes.c_int
lib.shim_translate.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_ulonglong, ctypes.c_ulonglong]
lib.shim_finalize.restype = ctypes.c_int
lib.shim_finalize.argtypes = [ctypes.c_void_p]
lib.shim_code.restype = ctypes.c_void_p
lib.shim_code.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_int)]
lib.shim_entry_off.restype = ctypes.c_ulonglong
lib.shim_entry_off.argtypes = [ctypes.c_void_p, ctypes.c_ulonglong]
lib.shim_destroy.argtypes = [ctypes.c_void_p]

CODE_BASE = 0x500000
STACK_TOP = 0x700000
STACK_SIZE = 0x10000
MEM_BASE  = 0x800000
STOP      = 0x400000

FAIL = 0

def check(name, expect, got, extra="", bits=64):
    global FAIL
    mask = (1 << bits) - 1
    expect &= mask
    if got is not None:
        got &= mask
    if expect == got:
        print(f"  ok   {name} = {expect:#x}")
    else:
        print(f"  FAIL {name}: ожидалось {expect:#x}, получено "
              f"{(got if got is not None else 0):#x} {extra}")
        FAIL += 1

def native(name, restype, argtypes, args):
    f = getattr(lib, name)
    f.restype = restype
    f.argtypes = argtypes
    return f(*args)

I = ctypes.c_int
L = ctypes.c_long
U = ctypes.c_uint
P = ctypes.c_void_p

def run_arm64(code, entry, args, mem_blob=None, mem_size=0x1000, timeout=1_000_000, count=2_000_000):
    mu = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    mu.mem_map(CODE_BASE, 0x4000)
    mu.mem_write(CODE_BASE, code)   # весь модуль с нулевого адреса, entry — смещение
    mu.mem_map(STACK_TOP - STACK_SIZE, STACK_SIZE)
    mu.mem_map(MEM_BASE, 0x4000)
    if mem_blob:
        mu.mem_write(MEM_BASE, mem_blob)
    for i, a in enumerate(args):
        mu.reg_write(UC_ARM64_REG_X0 + i, a & 0xFFFFFFFFFFFFFFFF)
    mu.reg_write(UC_ARM64_REG_SP, STACK_TOP - 0x100)
    mu.reg_write(UC_ARM64_REG_LR, STOP)
    mu.mem_map(STOP & ~0xFFF, 0x1000)
    try:
        mu.emu_start(CODE_BASE + entry, STOP, timeout=timeout, count=count)
    except UcError as e:
        pc = mu.reg_read(UC_ARM64_REG_PC)
        return None, f"UcError {e} pc={pc:#x} (entry={CODE_BASE + entry:#x})"
    pc = mu.reg_read(UC_ARM64_REG_PC)
    if pc != STOP:
        return None, f"не дошли до STOP: pc={pc:#x}"
    return mu.reg_read(UC_ARM64_REG_X0), None

# ——— один модуль: транслируем каждую функцию .text отдельно ———
m = lib.shim_create(1)
translated, skipped = [], []
for addr, size, name in allfns:
    fo = vaddr_to_off(addr)
    chunk = data[fo:fo + size]
    buf = ctypes.create_string_buffer(chunk)
    if lib.shim_translate(m, buf, addr, size) != 0:
        skipped.append(name)
        continue
    translated.append(name)
rc = lib.shim_finalize(m)
if rc != 0:
    print(f"[AOT] finalize провалился rc={rc}")
    sys.exit(2)
n = ctypes.c_int(0)
code_out = ctypes.string_at(lib.shim_code(m, ctypes.byref(n)), n.value)
entries = {}
for name in fns:
    addr, sz = fns[name]
    off = lib.shim_entry_off(m, addr)
    if name in translated:
        entries[name] = off
lib.shim_destroy(m)
print(f"[AOT] модуль: {len(translated)} фн → {len(code_out)} B ARM64; "
      f"пропущено: {skipped or 'нет'}")

def get(name):
    if name not in entries:
        raise KeyError(name)
    return code_out, entries[name]

print("[AOT x86-64 → ARM64, дифференциальный тест]")

# ---- fib ----
code, entry = get("fn_fib")
for n_ in (0, 1, 5, 10, 15):
    exp = native("fn_fib", I, [I], [n_])
    got, e = run_arm64(code, entry, [n_])
    check(f"fn_fib({n_})", exp, got, e or "", 32)

# ---- sum ----
code, entry = get("fn_sum")
for n_ in (4, 10, 100):
    exp = native("fn_sum", I, [I], [n_])
    got, e = run_arm64(code, entry, [n_])
    check(f"fn_sum(0..{n_ - 1})", exp, got, e or "", 32)

# ---- mix (6 int-аргументов) ----
code, entry = get("fn_mix")
for args in [(3, 5, 7, 11, 13, 17), (100, 200, 300, 400, 500, 600), (-5, 6, -7, 8, -9, 10)]:
    exp = native("fn_mix", I, [I] * 6, list(args))
    got, e = run_arm64(code, entry, [x & 0xFFFFFFFFFFFFFFFF for x in args])
    check(f"fn_mix{args}", exp, got, e or "", 32)

# ---- len (строка) ----
code, entry = get("fn_len")
s = b"hello aot world\x00"
exp = native("fn_len", U, [P], [ctypes.c_char_p(s)])
got, e = run_arm64(code, entry, [MEM_BASE], mem_blob=s)
check("fn_len", exp, got, e or "", 32)

# ---- универсальные ----
simple = [
    ("fn_max", I, [I, I, I], [(1, 2, 3), (9, 4, 7), (-1, -5, -3)]),
    ("fn_gcd", I, [I, I], [(48, 18), (17, 5), (100, 7)]),
    ("fn_fact", L, [I], [(0,), (1,), (10,), (12,)]),
    ("fn_bits", I, [I], [(0,), (255,), (1,)]),
    ("fn_clamp", I, [I, I, I], [(0, 5, 10), (-3, 0, 10), (50, 0, 10)]),
    ("fn_absd", I, [I], [(-5,), (7,), (0,)]),
    ("fn_nest", I, [I], [(0,), (7,), (20,)]),
    ("fn_stack", I, [I], [(3,), (0,), (-2,)]),
    ("fn_byte", I, [I], [(1,), (100,), (250,)]),
    ("fn_logic", I, [I, I], [(0x12, 0x34), (0xFF, 0x0F)]),
    ("fn_div", I, [I, I], [(10, 3), (-10, 3), (100, 7)]),
]
for name, rt, at, cases in simple:
    try:
        code, entry = get(name)
    except KeyError:
        print(f"  FAIL {name}: нет входа в модуле"); FAIL += 1; continue
    for args in cases:
        exp = native(name, rt, at, list(args))
        got, e = run_arm64(code, entry, [a & 0xFFFFFFFFFFFFFFFF for a in args])
        check(f"{name}{args}", exp, got, e or "", 32 if rt is I else 64)

# ---- deep (длинный цикл) ----
code, entry = get("fn_deep")
for x in (0, 7, 999999, -12345):
    exp = native("fn_deep", I, [I], [x])
    got, e = run_arm64(code, entry, [x & 0xFFFFFFFFFFFFFFFF], timeout=30_000_000, count=300_000_000)
    check(f"fn_deep({x})", exp, got, e or "", 32)

# ---- lea (два long) ----
code, entry = get("fn_lea")
for a, b in [(2, 3), (1000000000, 7), (-5, 9)]:
    exp = native("fn_lea", L, [L, L], [a, b])
    got, e = run_arm64(code, entry, [a & 0xFFFFFFFFFFFFFFFF, b & 0xFFFFFFFFFFFFFFFF])
    check(f"fn_lea({a},{b})", exp, got, e or "")

print()
print(("PASSED" if FAIL == 0 else "FAILED") + f": {FAIL} failed")
sys.exit(1 if FAIL else 0)
