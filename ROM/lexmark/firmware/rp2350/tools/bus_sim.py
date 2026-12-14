#!/usr/bin/env python3
"""Cycle-level simulation of the bus engine against a modelled 8088 bus.

Runs the *assembled* PIO programs (parsed from the ww_bus.pio.h that pioasm
generates in the build directory) on a small RP2350 PIO model, with a DMA
latency model and a stream of random 8088 bus cycles, and checks that:

  * every read of the ROM window or a claimed port has the right byte on
    AD0-7 across the 8088's sample point;
  * the board never drives the bus outside its own read cycles;
  * the Pico never drives its side of the transceiver while DIR = listen;
  * every write the ARM code should see is captured, with the right data;
  * ww_lookup and ww_drive never fall out of step.

Usage:  bus_sim.py <build_dir>/ww_bus.pio.h [--cycles N] [--dma A D] [--seed S]
        [--hold H] [--sample S]

Times are in 150 MHz PIO cycles (6.67 ns); one 8088 T-state at 5 MHz is 30.
The bus timing model is an estimate from the 8088 data sheet; replace it with
logic-analyser measurements during bring-up.
"""
import argparse
import random
import re
import sys
from collections import deque

T = 30  # PIO cycles per 8088 T-state (200 ns at 150 MHz)

# ---------------------------------------------------------------------------
# Load programs from the pioasm-generated header
# ---------------------------------------------------------------------------

def load_programs(path):
    text = open(path).read()
    progs = {}
    for m in re.finditer(r"static (?:__pio_const|const) uint16_t (\w+)_program_instructions\[\] = \{(.*?)\};", text, re.S):
        name = m.group(1)
        words = [int(w, 16) for w in re.findall(r"0x([0-9a-f]{4}),", m.group(2))]
        wt = int(re.search(rf"#define {name}_wrap_target (\d+)", text).group(1))
        wr = int(re.search(rf"#define {name}_wrap (\d+)", text).group(1))
        origin = re.search(rf"{name}_program = \{{.*?\.origin = (-?\d+)", text, re.S)
        progs[name] = dict(words=words, wrap_target=wt, wrap=wr,
                           origin=int(origin.group(1)) if origin else -1)
    defines = {k: int(v) for k, v in re.findall(r"#define (\w+) (\d+)\n", text)}
    return progs, defines


# ---------------------------------------------------------------------------
# PIO model (the subset these programs use)
# ---------------------------------------------------------------------------

class Block:
    def __init__(self, name, gpio_base):
        self.name, self.gpio_base = name, gpio_base
        self.mem = [None] * 32
        self.irq = 0
        self.pending_set = 0
        self.prev = self.next = None
        self.sms = []

    def load(self, prog, offset):
        for i, w in enumerate(prog["words"]):
            # relocate JMP targets (pioasm emits them relative to offset 0)
            if (w >> 13) == 0:
                w = (w & ~0x1f) | ((w & 0x1f) + offset)
            assert self.mem[offset + i] is None, "program overlap"
            self.mem[offset + i] = w
        return offset


class SM:
    def __init__(self, block, name, offset, prog, *, in_base=0, out_base=0, out_count=0,
                 set_base=0, set_count=0, jmp_pin=0, in_right=True, out_right=True):
        self.b, self.name = block, name
        self.wrap_target = offset + prog["wrap_target"]
        self.wrap = offset + prog["wrap"]
        self.pc = self.wrap_target
        self.x = self.y = self.isr = self.osr = 0
        self.isr_n = 0
        self.tx, self.rx = deque(), deque()
        self.delay = 0
        self.in_base, self.out_base, self.out_count = in_base, out_base, out_count
        self.set_base, self.set_count, self.jmp_pin = set_base, set_count, jmp_pin
        self.in_right, self.out_right = in_right, out_right
        block.sms.append(self)

    # ---- helpers -------------------------------------------------------
    def irq_block(self, mode):
        return {0: self.b, 1: self.b.prev, 3: self.b.next}[mode]

    def write_pins(self, sim, base, count, value, dirs=False):
        for i in range(count):
            pin = base + i
            bit = (value >> i) & 1
            (sim.pin_dir if dirs else sim.pin_out)[pin] = bit

    def step(self, sim):
        if self.delay:
            self.delay -= 1
            return
        w = self.b.mem[self.pc]
        op, delay, arg = w >> 13, (w >> 8) & 0x1f, w & 0xff
        nxt = self.wrap_target if self.pc == self.wrap else self.pc + 1
        jumped = None
        pins = sim.sampled  # GPIO as seen through the 2-cycle synchroniser

        if op == 0:  # JMP
            cond, addr = arg >> 5, arg & 0x1f
            take = {0: True, 1: self.x == 0, 3: self.y == 0, 5: self.x != self.y,
                    6: (pins >> self.jmp_pin) & 1 == 1}.get(cond)
            if cond == 2:
                take = self.x != 0
                self.x = (self.x - 1) & 0xffffffff
            if take is None:
                raise NotImplementedError(f"jmp cond {cond}")
            if take:
                jumped = addr
        elif op == 1:  # WAIT
            pol, src, idx = arg >> 7, (arg >> 5) & 3, arg & 0x1f
            if src == 0:  # gpio (absolute, plus block base)
                if ((pins >> (idx + self.b.gpio_base)) & 1) != pol:
                    return  # stall
            elif src == 2:  # irq
                blk = self.irq_block(idx >> 3)
                bit = 1 << (idx & 7)
                if bool(blk.irq & bit) != bool(pol):
                    return
                if pol:
                    blk.irq &= ~bit
            else:
                raise NotImplementedError("wait src")
        elif op == 2:  # IN
            src, n = arg >> 5, (arg & 0x1f) or 32
            val = {0: (pins >> self.in_base), 1: self.x, 2: self.y, 3: 0}[src] & ((1 << n) - 1)
            if self.in_right:
                self.isr = ((self.isr >> n) | (val << (32 - n))) & 0xffffffff if n < 32 else val
            else:
                self.isr = ((self.isr << n) | val) & 0xffffffff
            self.isr_n = min(32, self.isr_n + n)
        elif op == 3:  # OUT
            dst, n = arg >> 5, (arg & 0x1f) or 32
            mask = (1 << n) - 1
            if self.out_right:
                val = self.osr & mask
                self.osr = (self.osr >> n) if n < 32 else 0
            else:
                val = (self.osr >> (32 - n)) & mask
                self.osr = (self.osr << n) & 0xffffffff
            if dst == 0:
                self.write_pins(sim, self.out_base, self.out_count, val)
            elif dst == 1:
                self.x = val
            elif dst == 2:
                self.y = val
            elif dst == 3:
                pass
            elif dst == 5:
                jumped = val
            else:
                raise NotImplementedError(f"out dst {dst}")
        elif op == 4:  # PUSH / PULL
            if arg & 0x80:  # pull
                if not self.tx:
                    return
                self.osr = self.tx.popleft()
            else:  # push
                if len(self.rx) >= 4:
                    if arg & 0x20:      # Block bit set: stall until there is room
                        return
                    self.isr, self.isr_n = 0, 0   # noblock: data is dropped
                else:
                    self.rx.append(self.isr)
                    self.isr, self.isr_n = 0, 0
        elif op == 5:  # MOV
            dst, mop, src = arg >> 5, (arg >> 3) & 3, arg & 7
            val = {0: pins >> self.in_base, 1: self.x, 2: self.y, 3: 0,
                   6: self.isr, 7: self.osr}[src] & 0xffffffff
            if mop == 1:
                val ^= 0xffffffff
            elif mop == 2:
                val = int(f"{val:032b}"[::-1], 2)
            if dst == 1:
                self.x = val
            elif dst == 2:
                self.y = val
            elif dst == 3:
                self.write_pins(sim, self.out_base, self.out_count, val, dirs=True)
            elif dst == 6:
                self.isr, self.isr_n = val, 0
            elif dst == 7:
                self.osr = val
            else:
                raise NotImplementedError(f"mov dst {dst}")
        elif op == 6:  # IRQ
            clr, wait_, idx = (arg >> 6) & 1, (arg >> 5) & 1, arg & 0x1f
            blk = self.irq_block(idx >> 3)
            bit = 1 << (idx & 7)
            if wait_:
                raise NotImplementedError("irq wait")
            if clr:
                blk.irq &= ~bit
            else:
                blk.pending_set |= bit
        elif op == 7:  # SET
            dst, val = arg >> 5, arg & 0x1f
            if dst == 0:
                self.write_pins(sim, self.set_base, self.set_count, val)
            elif dst == 1:
                self.x = val
            elif dst == 2:
                self.y = val
            else:
                raise NotImplementedError("set dst")

        self.pc = jumped if jumped is not None else nxt
        self.delay = delay


# ---------------------------------------------------------------------------
# 8088 bus model
# ---------------------------------------------------------------------------

class BusCycle:
    def __init__(self, t0, kind, addr, data, ale_hold, wr_delay, idle_after, wait_states):
        self.t0, self.kind, self.addr, self.data = t0, kind, addr, data
        self.ale_rise, self.ale_fall = t0 + 3, t0 + 24
        self.addr_hold_end = self.ale_fall + ale_hold
        self.t3_end = t0 + 3 * T + wait_states * T   # start of T4: CPU samples here
        self.wr_low = (t0 + T + wr_delay, self.t3_end + 5) if kind in ("memw", "iow") else None
        self.end = self.t3_end + T + idle_after * T  # next cycle's T1

    @property
    def io(self):
        return self.kind in ("ior", "iow")

    @property
    def is_read(self):
        return self.kind in ("memr", "ior")


def make_cycles(n, rng, rom, ports, wait_states):
    cycles, t = [], 50
    for _ in range(n):
        r = rng.random()
        if r < 0.35:
            kind, addr = "memr", 0x80000 + rng.randrange(0x8000)            # our window
        elif r < 0.55:
            kind, addr = "memr", rng.choice([rng.randrange(0x80000),       # RAM / other ROM
                                             0x88000 + rng.randrange(0x78000)])
        elif r < 0.75:
            kind, addr = "memw", rng.randrange(0x80000)                    # RAM write
        elif r < 0.80:
            kind, addr = "memw", 0x80000 + rng.randrange(0x80000)          # upper-half write
        elif r < 0.88:
            kind, addr = "ior", rng.choice(list(ports) + [0x331 ^ 0x8000, 0x332, rng.randrange(0x10000)])
        else:
            kind, addr = "iow", rng.choice([0x330, 0x331, rng.randrange(0x10000)])
        data = rng.randrange(256)
        c = BusCycle(t, kind, addr, data, ale_hold=rng.randint(6, 9), wr_delay=rng.randint(2, 16),
                     idle_after=rng.choice([0, 0, 0, 1, 2]), wait_states=wait_states)
        cycles.append(c)
        t = c.end
    return cycles


ALE_RING = None   # set by --ale-ring: (delay, width) of a false ALE pulse after each fall


def raw_pins(c, t, rng_bits):
    """GPIO0-22 as presented to the board by the bus during cycle c at time t."""
    v = 0
    if c.ale_rise <= t < c.ale_fall:
        v |= 1 << 20
    if ALE_RING and c.ale_fall + ALE_RING[0] <= t < c.ale_fall + ALE_RING[0] + ALE_RING[1]:
        v |= 1 << 20                                     # ringing just after the fall
    if c.io:
        v |= 1 << 21
    if not (c.wr_low and c.wr_low[0] <= t < c.wr_low[1]):
        v |= 1 << 22
    addr = c.addr if not c.io else c.addr & 0xffff
    if t >= c.t0 + 5:
        v |= ((addr >> 8) & 0xff) << 8                   # A8-A15: whole cycle
        if t < c.addr_hold_end:
            v |= (addr & 0xff) | (((addr >> 16) & 0xf) << 16)
        else:
            v |= (rng_bits & 0xf) << 16                  # A16-19 now carry status
            if c.kind in ("memw", "iow") and t >= c.t0 + T + 5:
                v |= c.data
            else:
                v |= (rng_bits >> 4) & 0xff              # floating / someone else
    return v


# ---------------------------------------------------------------------------
# Simulation
# ---------------------------------------------------------------------------

class Sim:
    def __init__(self, progs, args):
        self.args = args
        self.pin_out = [0] * 48
        self.pin_dir = [0] * 48
        self.pin_out[40] = 1          # DIR starts high (listen)
        self.pin_dir[40] = 1
        self.history = deque([0, 0, 0], maxlen=3)
        self.sampled = 0

        self.p0, self.p1, self.p2 = Block("PIO0", 0), Block("PIO1", 16), Block("PIO2", 0)
        self.p0.prev, self.p0.next = self.p2, self.p1
        self.p1.prev, self.p1.next = self.p0, self.p2
        self.p2.prev, self.p2.next = self.p1, self.p0

        d = progs["ww_drive"]
        self.p0.load(d, 0)
        self.drive = SM(self.p0, "drive", 0, d, out_base=0, out_count=8, jmp_pin=22)
        x = progs["ww_xcvr"]
        self.p1.load(x, 0)
        self.xcvr = SM(self.p1, "xcvr", 0, x, set_base=40, set_count=1)
        lk, wr = progs["ww_lookup"], progs["ww_write"]
        self.p2.load(lk, 0)
        self.lookup = SM(self.p2, "lookup", 0, lk, jmp_pin=21, in_right=True)
        self.p2.load(wr, len(lk["words"]))
        self.writer = SM(self.p2, "write", len(lk["words"]), wr, jmp_pin=22, in_right=False)

        self.ROM_BASE, self.PORT_BASE = 0x2002, 0x2001
        self.lookup.x, self.lookup.y = self.ROM_BASE, self.PORT_BASE

        # DMA model
        self.dma_addr_q = deque()   # (ready_time, pointer)
        self.dma_data_q = deque()   # (ready_time, entry)
        self.ring = []

    def table_entry(self, ptr):
        base, idx = ptr >> 16, (ptr & 0xffff) >> 1
        if base == self.ROM_BASE:
            return 0x100 | self.rom[idx]
        if base == self.PORT_BASE:
            return (0x100 | self.ports[idx]) if idx in self.ports else 0
        raise AssertionError(f"bad pointer {ptr:#x}")

    def dma_step(self, t):
        la, ld = self.args.dma
        # address channel: lookup RX -> data channel trigger
        if self.lookup.rx and len(self.dma_addr_q) == 0:
            self.dma_addr_q.append((t + la, self.lookup.rx.popleft()))
        if self.dma_addr_q and self.dma_addr_q[0][0] <= t and not self.dma_data_q:
            _, ptr = self.dma_addr_q.popleft()
            self.dma_data_q.append((t + ld, self.table_entry(ptr)))
        if self.dma_data_q and self.dma_data_q[0][0] <= t and len(self.drive.tx) < 4:
            _, e = self.dma_data_q.popleft()
            self.drive.tx.append((e | (e << 16)) & 0xffffffff)
        # ring channel
        while self.writer.rx:
            self.ring.append(self.writer.rx.popleft())
        # the ARM code drains ww_xcvr's reads-answered counter
        self.xcvr.rx.clear()

    def run(self, cycles):
        errors = []
        rng = random.Random(self.args.seed + 1)
        ci = 0
        t_end = cycles[-1].end
        driving_log = []  # (t, driving_bus, value)
        for t in range(cycles[0].t0 - 20, t_end):
            while ci + 1 < len(cycles) and t >= cycles[ci].end:
                ci += 1
            c = cycles[ci]
            bus = raw_pins(c, t, rng.getrandbits(12)) if t >= c.t0 else raw_pins(c, c.t0 - 1, 0) & ~(1 << 20)

            # What the Pico sees on GPIO0-7 depends on the transceiver direction
            dir_listen = self.pin_out[40] == 1
            pico_drives = any(self.pin_dir[i] for i in range(8))
            if dir_listen:
                seen = bus
            else:
                own = sum(self.pin_out[i] << i for i in range(8)) if pico_drives else 0
                seen = (bus & ~0xff) | own
            self.history.append(seen)
            self.sampled = self.history[0]  # 2-cycle synchroniser

            for sm in (self.drive, self.xcvr, self.lookup, self.writer):
                sm.step(self)
            for blk in (self.p0, self.p1, self.p2):
                blk.irq |= blk.pending_set
                blk.pending_set = 0
            self.dma_step(t)

            # ---- checks ----
            if pico_drives and dir_listen:
                errors.append(f"t={t}: Pico drives GPIO0-7 while DIR=listen (contention)")
            bus_driven = not dir_listen
            driving_log.append((t, bus_driven, pico_drives,
                                sum(self.pin_out[i] << i for i in range(8))))
        return errors, driving_log

    def check(self, cycles, log):
        errors = []
        by_t = {t: (bd, pd, v) for t, bd, pd, v in log}
        setup, hold = self.args.sample
        stats = {"our_reads": 0, "first_drive": [], "release": []}
        for c in cycles:
            ours = c.is_read and (
                (not c.io and 0x80000 <= c.addr < 0x88000) or
                (c.io and (c.addr & 0xffff) in self.ports))
            window = range(c.t0, c.end)
            drive_ts = [t for t in window if t in by_t and by_t[t][0]]
            if not ours:
                if drive_ts:
                    errors.append(f"cycle@{c.t0} {c.kind} {c.addr:#x}: bus driven but not ours")
                continue
            stats["our_reads"] += 1
            want = self.rom[c.addr - 0x80000] if not c.io else self.ports[c.addr & 0xffff]
            for t in range(c.t3_end - setup, c.t3_end + hold):
                bd, pd, v = by_t[t]
                if not (bd and pd and v == want):
                    errors.append(f"cycle@{c.t0} {c.kind} {c.addr:#x}: wrong/missing data at "
                                  f"t3_end{t - c.t3_end:+d} (driving={bd},{pd} value={v:#x} want={want:#x})")
                    break
            if drive_ts:
                stats["first_drive"].append(drive_ts[0] - c.ale_fall)
                stats["release"].append(drive_ts[-1] + 1 - c.ale_fall)
                if drive_ts[-1] >= c.t3_end + T:
                    errors.append(f"cycle@{c.t0}: still driving into the next T1")
        # writes
        want = [(c.addr & (0xffff if c.io else 0xfffff), c.data, c.io) for c in cycles
                if c.kind in ("memw", "iow") and
                ((c.io and c.addr < 0x8000) or (not c.io and 0x80000 <= c.addr < 0x88000))]
        got = [((w >> 8) & (0xffff if (w >> 29) & 1 else 0xfffff), w & 0xff, bool((w >> 29) & 1))
               for w in self.ring]
        if got != want:
            n = next((i for i, (a, b) in enumerate(zip(got, want)) if a != b), min(len(got), len(want)))
            errors.append(f"write capture mismatch at #{n}: got {got[n:n+2]} want {want[n:n+2]} "
                          f"(got {len(got)}, want {len(want)})")
        stats["writes"] = len(want)
        return errors, stats


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("header")
    ap.add_argument("--cycles", type=int, default=20000)
    ap.add_argument("--dma", type=int, nargs=2, default=[4, 4],
                    help="DMA latency in cycles: address channel, data channel")
    ap.add_argument("--sample", type=int, nargs=2, default=[5, 2],
                    help="8088 data setup and hold around the sample point, in cycles")
    ap.add_argument("--wait-states", type=int, default=0)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--ale-ring", type=int, nargs=2, metavar=("DELAY", "WIDTH"),
                    help="add a false ALE pulse WIDTH PIO cycles long, DELAY cycles "
                         "after every ALE fall (models ringing on a long cable)")
    args = ap.parse_args()
    global ALE_RING
    ALE_RING = args.ale_ring

    progs, defines = load_programs(args.header)
    rng = random.Random(args.seed)
    sim = Sim(progs, args)
    sim.rom = [rng.randrange(256) for _ in range(0x8000)]
    sim.ports = {0x330: 0x5a, 0x331: 0xa5}
    cycles = make_cycles(args.cycles, rng, sim.rom, sim.ports, args.wait_states)

    errs, log = sim.run(cycles)
    errs2, stats = sim.check(cycles, log)
    errs += errs2
    ns = lambda c: f"{c * 1000 / 150:.0f} ns"
    fd, rl = stats["first_drive"], stats["release"]
    print(f"{len(cycles)} bus cycles, {stats['our_reads']} reads answered, {stats['writes']} writes captured")
    print(f"DMA latency {args.dma}, wait states {args.wait_states}")
    if fd:
        print(f"bus driven from ALE fall +{ns(min(fd))}..{ns(max(fd))}, "
              f"released at +{ns(min(rl))}..{ns(max(rl))}; 8088 samples at +{ns(cycles[0].t3_end - cycles[0].ale_fall)}")
    if errs:
        print(f"FAIL: {len(errs)} problems; first few:")
        for e in errs[:10]:
            print("  " + e)
        sys.exit(1)
    print("PASS")


if __name__ == "__main__":
    main()
