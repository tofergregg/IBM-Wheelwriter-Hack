#!/usr/bin/env python3
"""End-to-end test of the dump path, without hardware.

  1. Runs module8088/dump.bin in an 8086 emulator (Unicorn), with a fake
     1 MB memory map, called the way the WW30 boot ROM calls modules
     (far call to offset 6 with a boot-mode byte in AL).
  2. Captures its writes to the 0x80000 window, as the RP2350's ww_write
     state machine would, and toggles the FLOW byte to exercise flow control.
  3. Feeds the writes through the RP2350's own parser (ww_dump.c, compiled
     for the host) and the resulting text through tools/wwdump.py --replay.
  4. Checks every dumped file byte for byte against the fake memory, and
     that the module returned with all registers and flags intact.

Also checks ww_module.c's region rewrite: the WW30 checksum must still pass
and the module must dump the new regions.

    pip install unicorn
    python3 tools/test/test_dump.py [--rom-dir DIR]

--rom-dir: put real ROM images (wheelwriter30-tc531001.bin at E0000,
wheelwriter30-pn1430886.bin at 40000) into the fake memory map.
"""
import argparse
import os
import random
import subprocess
import sys
import tempfile

from unicorn import Uc, UC_ARCH_X86, UC_MODE_16, UC_HOOK_MEM_WRITE, UC_HOOK_CODE
from unicorn.x86_const import *

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
SRC = os.path.join(ROOT, "rp2350", "src")
MODULE = os.path.join(ROOT, "module8088", "dump.bin")
sys.path.insert(0, os.path.join(ROOT, "module8088"))
from wwmod import ww30_checksum  # noqa: E402

WINDOW = 0x80000
FLOW = WINDOW + 0x7F10
RET_STUB = 0x00500           # 0050:0000 holds HLT; the module returns here
STACK_TOP = 0x1F000 + 0xFFF0  # caller's SS:SP


def build_host_tool(tmp):
    exe = os.path.join(tmp, "dump_host")
    subprocess.run(["cc", "-O2", "-Wall", "-I", SRC, "-o", exe,
                    os.path.join(HERE, "dump_host.c"),
                    os.path.join(SRC, "ww_dump.c"), os.path.join(SRC, "ww_module.c")],
                   check=True)
    return exe


def fake_memory(rng, rom_dir):
    mem = bytearray(rng.randbytes(0x100000))
    if rom_dir:
        for name, base in (("wheelwriter30-tc531001.bin", 0xE0000),
                           ("wheelwriter30-pn1430886.bin", 0x40000)):
            p = os.path.join(rom_dir, name)
            if os.path.exists(p):
                data = open(p, "rb").read()
                mem[base:base + len(data)] = data
    mem[RET_STUB] = 0xF4     # HLT
    return mem


def run_module(module, mem, rng, stall_pattern):
    """Run the module; return (window writes, register check ok, final memory)."""
    uc = Uc(UC_ARCH_X86, UC_MODE_16)
    uc.mem_map(0, 0x100000)
    image = bytearray(b"\xff" * 0x8000)
    image[:len(module)] = module
    mem = bytearray(mem)
    mem[WINDOW:WINDOW + 0x8000] = image
    uc.mem_write(0, bytes(mem))

    writes = []
    state = {"data_writes": 0, "stall_left": 0}

    def on_write(uc, access, addr, size, value, user):
        if WINDOW <= addr < WINDOW + 0x8000:
            for i in range(size):
                writes.append((addr - WINDOW + i, (value >> (8 * i)) & 0xFF))
            if addr - WINDOW == 0x7F02:
                state["data_writes"] += 1
                if stall_pattern and state["data_writes"] % stall_pattern[0] == 0:
                    state["stall_left"] = stall_pattern[1]
                    uc.mem_write(FLOW, b"\x00")

    def on_code(uc, addr, size, user):
        # The window is ROM: undo any byte the module wrote into it, except
        # the FLOW byte, which the RP2350 controls.
        if state["stall_left"]:
            state["stall_left"] -= 1
            if state["stall_left"] == 0:
                uc.mem_write(FLOW, b"\xff")

    uc.hook_add(UC_HOOK_MEM_WRITE, on_write)
    if stall_pattern:
        uc.hook_add(UC_HOOK_CODE, on_code)

    # Caller state, as the boot ROM would have it, then a far call to 8000:0006.
    regs = {UC_X86_REG_AX: 0x1234, UC_X86_REG_BX: 0x2345, UC_X86_REG_CX: 0x3456,
            UC_X86_REG_DX: 0x4567, UC_X86_REG_SI: 0x5678, UC_X86_REG_DI: 0x6789,
            UC_X86_REG_BP: 0x789A, UC_X86_REG_DS: 0x1111, UC_X86_REG_ES: 0x2222}
    for r, v in regs.items():
        uc.reg_write(r, v)
    uc.reg_write(UC_X86_REG_AX, 0x1205)         # AL = boot-mode byte 05
    regs[UC_X86_REG_AX] = 0x1205
    uc.reg_write(UC_X86_REG_SS, 0x1F00)
    sp = 0xFFF0
    sp -= 2; uc.mem_write(0x1F000 + sp, (0x0050).to_bytes(2, "little"))   # return CS
    sp -= 2; uc.mem_write(0x1F000 + sp, (0x0000).to_bytes(2, "little"))   # return IP
    uc.reg_write(UC_X86_REG_SP, sp)
    uc.reg_write(UC_X86_REG_EFLAGS, 0x0002)     # IF clear, like a cli'd caller
    uc.reg_write(UC_X86_REG_CS, 0x8000)
    uc.emu_start(WINDOW + 6, RET_STUB, count=200_000_000)

    ok = all(uc.reg_read(r) == v for r, v in regs.items())
    ok &= uc.reg_read(UC_X86_REG_SP) == 0xFFF0
    ok &= (uc.reg_read(UC_X86_REG_EFLAGS) & 0x0200) == 0   # IF restored
    # Memory as it ended up: the module's own stack pushes land in RAM that
    # it may dump, so compare against this, not the starting contents.
    return writes, ok, bytes(uc.mem_read(0, 0x100000))


def check(label, module, mem, regions, exe, tmp, rng, stall_pattern=None, expect_timeout=False):
    writes, regs_ok, final = run_module(module, mem, rng, stall_pattern)
    feed = "\n".join(f"{o:x} {d:x}" for o, d in writes) + "\n"
    text = subprocess.run([exe, "feed"], input=feed, capture_output=True, text=True,
                          check=True).stdout
    log = os.path.join(tmp, f"{label}.log")
    open(log, "w").write(text)
    out = os.path.join(tmp, label)
    r = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "wwdump.py"),
                        "--replay", log, "--out", out], capture_output=True, text=True)
    problems = []
    if not regs_ok:
        problems.append("registers/stack/flags not restored")
    if r.returncode != 0:
        problems.append("wwdump reported problems:\n" + r.stdout)
    for seg, paras in regions:
        start, n = seg * 16, paras * 16
        name = os.path.join(out, f"mem_{start:05X}-{start + n - 1:05X}.bin")
        if not os.path.exists(name):
            problems.append(f"missing {name}")
            continue
        want = bytearray(final[start:start + n])
        got = bytearray(open(name, "rb").read())
        # The module's own stack (just below 1F00:FFF0) keeps changing while
        # it runs, so ignore that 256-byte area.
        for a in range(STACK_TOP - 0x100, STACK_TOP):
            if start <= a < start + n and len(got) == n:
                got[a - start] = want[a - start]
        if got != want:
            problems.append(f"{name} differs from memory")
    if ("#T" in text) != expect_timeout:
        problems.append(f"flow-control timeout {'missing' if expect_timeout else 'unexpected'}")
    status = "PASS" if not problems else "FAIL"
    print(f"{status}: {label}: {len(writes)} window writes")
    for p in problems:
        print("   " + p)
    if label == "default":
        print("\n".join("   " + l for l in r.stdout.splitlines() if "id " in l or "Option" in l))
    return not problems


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--rom-dir")
    args = ap.parse_args()
    rng = random.Random(1)
    module = open(MODULE, "rb").read()
    paras = module[4] | (module[5] << 8)
    assert ww30_checksum(module, paras) == module[(paras - 1) * 16 + 14], "module checksum"

    with tempfile.TemporaryDirectory() as tmp:
        exe = build_host_tool(tmp)
        mem = fake_memory(rng, args.rom_dir)
        ok = True

        # 1. Default regions, no flow control stalls
        default = [(0x0000, 0x2000), (0x2000, 0x6000), (0x8800, 0x7800)]
        ok &= check("default", module, mem, default, exe, tmp, rng)

        # 2. Regions rewritten by ww_module.c, with frequent FLOW stalls
        regions = [(0x4000, 0x0B00), (0xE000, 0x0100), (0x0000, 0x0040)]
        patched = os.path.join(tmp, "patched.bin")
        subprocess.run([exe, "regions", MODULE, patched] +
                       [f"{s:04x}:{p:04x}" for s, p in regions], check=True)
        pmod = open(patched, "rb").read()
        assert ww30_checksum(pmod, paras) == pmod[(paras - 1) * 16 + 14], "patched checksum"
        ok &= check("patched+stalls", pmod, mem, regions, exe, tmp, rng, stall_pattern=(37, 400))

        # 3. FLOW stuck at 00: the module must time out and still finish
        stuck = [(0x4000, 0x0010)]
        subprocess.run([exe, "regions", MODULE, patched, "4000:0010"], check=True)
        pmod = open(patched, "rb").read()
        ok &= check("flow-stuck", pmod, mem, stuck, exe, tmp, rng,
                    stall_pattern=(1, 10**9), expect_timeout=True)

    print("ALL PASS" if ok else "SOME TESTS FAILED")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
