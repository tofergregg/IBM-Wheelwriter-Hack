"""Run rpc.bin in an 8086 emulator: boot entry, then one remote call."""
import struct, sys
from unicorn import *
from unicorn.x86_const import *

mod = open(sys.argv[1] if len(sys.argv) > 1 else 'rpc.bin', 'rb').read()
mu = Uc(UC_ARCH_X86, UC_MODE_16)
mu.mem_map(0, 0x100000)
mu.mem_write(0x80000, mod)
ports = {0xEA: 0x20}
outs = []
def on_in(uc, port, size, ud):
    return ports.get(port, 0xFF)
def on_out(uc, port, size, value, ud):
    outs.append((port, value)); ports[port] = value
mu.hook_add(UC_HOOK_INSN, on_in, None, 1, 0, UC_X86_INS_IN)
mu.hook_add(UC_HOOK_INSN, on_out, None, 1, 0, UC_X86_INS_OUT)
def on_intr(uc, intno, ud):
    # Unicorn raises INT n as an exception: emulate the real-mode INT here.
    ip = uc.reg_read(UC_X86_REG_IP); cs = uc.reg_read(UC_X86_REG_CS)
    sp = uc.reg_read(UC_X86_REG_SP); ss = uc.reg_read(UC_X86_REG_SS)
    fl = uc.reg_read(UC_X86_REG_FLAGS) & 0xFFFF
    sp = (sp - 6) & 0xFFFF
    uc.mem_write(ss * 16 + sp, struct.pack('<HHH', ip, cs, fl))
    uc.reg_write(UC_X86_REG_SP, sp)
    uc.reg_write(UC_X86_REG_FLAGS, fl & ~0x0300)
    off, seg = struct.unpack('<HH', uc.mem_read(intno * 4, 4))
    uc.reg_write(UC_X86_REG_CS, seg); uc.reg_write(UC_X86_REG_IP, off)
mu.hook_add(UC_HOOK_INTR, on_intr)
win_writes = []
def on_write(uc, access, addr, size, value, ud):
    if 0x80000 <= addr < 0x88000:
        for i in range(size):
            win_writes.append((addr - 0x80000 + i, (value >> (8 * i)) & 0xFF))
mu.hook_add(UC_HOOK_MEM_WRITE, on_write)

# Fake INT 6Bh at 1000:0000: AX += 1, BX = 1234h, CX = SI, ES = DS, set carry, IRET.
fake = bytes([0x40, 0xBB, 0x34, 0x12, 0x89, 0xF1, 0x1E, 0x07,
              0x55, 0x89, 0xE5, 0x83, 0x4E, 0x06, 0x01, 0x5D, 0xCF])
#  inc ax; mov bx,1234h; mov cx,si; push ds; pop es; push bp; mov bp,sp; or word [bp+6],1; pop bp; iret
mu.mem_write(0x10000, fake)
mu.mem_write(0x6B * 4, struct.pack('<HH', 0x0000, 0x1000))
# Fake keyboard service INT 4Ah at 1100:0000:
#   AH=0: returns the word at 1100:0100 in AX (a key, or 2000h = none), BX=9C11h, carry set
#   AH=1: returns AX=0055h, BX=7777h
kb = bytes([0x84, 0xE4,             # test ah,ah
            0x75, 0x10,             # jnz +16 -> ah1
            0x2E, 0xA1, 0x00, 0x01, # mov ax,[cs:0100h]
            0xBB, 0x11, 0x9C,       # mov bx,9C11h
            0x55, 0x89, 0xE5,       # push bp; mov bp,sp
            0x83, 0x4E, 0x06, 0x01, # or word [bp+6],1
            0x5D, 0xCF,             # pop bp; iret
            0x90, 0x90,
            0xB8, 0x55, 0x00,       # ah1: mov ax,0055h
            0xBB, 0x77, 0x77,       # mov bx,7777h
            0xCF])                  # iret
mu.mem_write(0x11000, kb)
mu.mem_write(0x4A * 4, struct.pack('<HH', 0x0000, 0x1100))

# Return stub: HLT at 0000:0500
mu.mem_write(0x500, b'\xF4')

def far_call(seg, off):
    sp = 0x7000
    mu.reg_write(UC_X86_REG_SS, 0); mu.reg_write(UC_X86_REG_SP, sp - 4)
    mu.mem_write(sp - 4, struct.pack('<HH', 0x0500, 0x0000))
    mu.reg_write(UC_X86_REG_CS, seg); mu.reg_write(UC_X86_REG_IP, off)
    mu.emu_start(seg * 16 + off, 0x501, count=100000)

def hw_interrupt(vec):
    off, seg = struct.unpack('<HH', mu.mem_read(vec * 4, 4))
    sp = 0x7000
    mu.reg_write(UC_X86_REG_SS, 0); mu.reg_write(UC_X86_REG_SP, sp - 6)
    mu.mem_write(sp - 6, struct.pack('<HHH', 0x0500, 0x0000, 0x0202))
    for r, v in ((UC_X86_REG_AX, 0xAAAA), (UC_X86_REG_DS, 0x0600), (UC_X86_REG_ES, 0x0700)):
        mu.reg_write(r, v)
    mu.reg_write(UC_X86_REG_CS, seg); mu.reg_write(UC_X86_REG_IP, off)
    mu.emu_start(seg * 16 + off, 0x501, count=100000)
    return [mu.reg_read(r) for r in (UC_X86_REG_AX, UC_X86_REG_DS, UC_X86_REG_ES, UC_X86_REG_SP)]

far_call(0x8000, 6)
off, seg = struct.unpack('<HH', mu.mem_read(0x7D * 4, 4))
print(f'vector 7Dh = {seg:04X}:{off:04X}; port EA = {ports[0xEA]:02X}; outs = {outs}')
assert seg == 0x8000 and ports[0xEA] & 0x20 == 0 and (0x331, 0x67) in outs

# Request: seq 5, INT 6Bh, AX=0700, BX=1111, CX=2222, DX=3333, SI=4444, DI=5555, ES=0, DS=0abc
req = struct.pack('<BBHHHHHHHH', 5, 0x6B, 0x0700, 0x1111, 0x2222, 0x3333, 0x4444, 0x5555, 0, 0x0ABC)
mu.mem_write(0x80000 + 0x7E00, req)
outs.clear(); win_writes.clear()
ax, ds, es, sp = hw_interrupt(0x7D)
print('outs', outs)
rep = dict(win_writes)
regs = [rep[0x7E40 + 2 * i] | (rep[0x7E40 + 2 * i + 1] << 8) for i in range(8)]
names = 'AX BX CX DX SI DI ES FL'.split()
print(' '.join(f'{n}={v:04X}' for n, v in zip(names, regs)), 'seq', rep.get(0x7E50))
assert regs[0] == 0x0701 and regs[1] == 0x1234 and regs[2] == 0x4444 and regs[3] == 0x3333
assert regs[4] == 0x4444 and regs[5] == 0x5555 and regs[6] == 0x0ABC and regs[7] & 1
assert rep[0x7E50] == 5 and win_writes[-1][0] == 0x7E50
assert outs[0] == (0xEA, 0x20 | ports.get(0xEA, 0) & 0) or outs[0][0] == 0xEA
assert (0xEB, 0x7C) in outs and outs[1] == (0x331, 0x17) and outs.index((0x331, 0x17)) < outs.index((0xEB, 0x7C)) and outs[-1] == (0x331, 0x67)
assert ports[0xEA] & 0x20 == 0, 'line 5 left masked'
assert (ax, ds, es, sp) == (0xAAAA, 0x0600, 0x0700, 0x7000), (hex(ax), hex(ds), hex(es), hex(sp))
print('PASS: registers restored, reply complete, handshake 17h then 67h')

# Keyboard hook
assert struct.unpack('<HH', mu.mem_read(0xF8 * 4, 4)) == (0, 0x1100), 'old INT 4Ah not kept in F8h'
assert struct.unpack('<HH', mu.mem_read(0x4A * 4, 4))[1] == 0x8000, 'INT 4Ah not hooked'
def int4a(ah):
    sp = 0x7000
    mu.reg_write(UC_X86_REG_SS, 0); mu.reg_write(UC_X86_REG_SP, sp - 6)
    mu.mem_write(sp - 6, struct.pack('<HHH', 0x0500, 0x0000, 0x0202))
    mu.reg_write(UC_X86_REG_AX, ah << 8); mu.reg_write(UC_X86_REG_DS, 0x0600)
    off, seg = struct.unpack('<HH', mu.mem_read(0x4A * 4, 4))
    mu.reg_write(UC_X86_REG_CS, seg); mu.reg_write(UC_X86_REG_IP, off)
    mu.emu_start(seg * 16 + off, 0x501, count=10000)
    return [mu.reg_read(r) for r in (UC_X86_REG_AX, UC_X86_REG_BX, UC_X86_REG_DS, UC_X86_REG_SP, UC_X86_REG_FLAGS)]
for key, expect_report in ((0x0881, True), (0x2881, True), (0x0800, True), (0x2000, False)):
    mu.mem_write(0x11100, struct.pack('<H', key)); win_writes.clear()
    ax, bx, ds, sp, fl = int4a(0)
    assert (ax, bx, ds, sp) == (key, 0x9C11, 0x0600, 0x7000) and fl & 1, (hex(ax), hex(bx), hex(ds), hex(sp))
    if expect_report:
        assert win_writes == [(0x7E60, key & 0xFF), (0x7E61, key >> 8), (0x7E62, 0x11), (0x7E63, 0x9C)], win_writes
    else:
        assert win_writes == [], win_writes
win_writes.clear()
ax, bx, ds, sp, fl = int4a(1)
assert (ax, bx, sp) == (0x0055, 0x7777, 0x7000) and win_writes == []
# Half-duplex: the board sets bit 0 of 7E70; keys are reported but swallowed
mu.mem_write(0x80000 + 0x7E70, b'\x01')
mu.mem_write(0x11100, struct.pack('<H', 0x2881)); win_writes.clear()
ax, bx, ds, sp, fl = int4a(0)
assert ax == 0x2000 and ds == 0x0600 and sp == 0x7000, hex(ax)
assert win_writes == [(0x7E60, 0x81), (0x7E61, 0x28), (0x7E62, 0x11), (0x7E63, 0x9C)], win_writes
mu.mem_write(0x80000 + 0x7E70, b'\x00')
print('PASS: keyboard hook reports keys, passes everything through, swallows in half-duplex')

# Hotkeys: (AL, key code) pairs at 7E71 are always swallowed, even in full
# duplex. The fake handler returns BX=9C11h: BH=9Ch, key code 1Ch.
def key_through(key, table):
    mu.mem_write(0x80000 + 0x7E71, bytes(table))
    mu.mem_write(0x11100, struct.pack('<H', key)); win_writes.clear()
    ax, bx, ds, sp, fl = int4a(0)
    assert (bx, ds, sp) == (0x9C11, 0x0600, 0x7000) and fl & 1
    assert win_writes == [(0x7E60, key & 0xFF), (0x7E61, key >> 8), (0x7E62, 0x11), (0x7E63, 0x9C)], win_writes
    return ax
blank = [0xFF] * 8
assert key_through(0x001B, blank) == 0x001B
assert key_through(0x001B, [0x1B, 0x01, 0x1B, 0x1C] + [0xFF] * 4) == 0x2000      # second entry
assert key_through(0x001B, [0xFF] * 6 + [0x1B, 0x1C]) == 0x2000                   # last entry
assert key_through(0x001B, [0x1B, 0x01, 0x1B, 0x09] + [0xFF] * 4) == 0x001B       # other keys
assert key_through(0x0081, [0x1B, 0x1C] + [0xFF] * 6) == 0x0081                   # same key, not Code
assert key_through(0x2081, [0x81, 0x1C] + [0xFF] * 6) == 0x2000                   # AH ignored
print('PASS: hotkeys swallowed in full duplex; other keys pass')

# Bit 1 of 7E70 (USB keyboard mode): every Code combination is swallowed,
# other keys still pass.
mu.mem_write(0x80000 + 0x7E70, b'\x02')
assert key_through(0x001B, blank) == 0x2000
assert key_through(0x0081, blank) == 0x0081
assert key_through(0x2040, blank) == 0x2040
mu.mem_write(0x80000 + 0x7E70, b'\x00')
assert key_through(0x001B, blank) == 0x001B
print('PASS: Code combinations swallowed in USB keyboard mode')
