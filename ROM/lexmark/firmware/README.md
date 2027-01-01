# Wheelwriter Interface firmware

Firmware for the Wheelwriter Interface board (Rev B): an RP2350B (Waveshare
RP2350B-Plus-W) on the Wheelwriter's 8088 option bus, replacing the IBM
printer option card.

```
firmware/
  rp2350/                  RP2350 firmware (Pico SDK)
    CMakeLists.txt
    boards/                board header for the Waveshare RP2350B-Plus-W
    src/
      ww_pins.h            GPIO map of the Rev B board
      ww_bus.pio           PIO state machines for the 8088 bus
      ww_bus.c / .h        DMA lookup, tables, write capture, init
      main.c               bring-up harness (USB serial log)
    tools/
      bin2c.py             embeds an option-ROM image at build time
      bus_sim.py           cycle-level simulation of the bus engine
  module8088/              8088 option modules (run on the typewriter's CPU)
    dump.asm               copies memory regions out through our window
    dump.bin               assembled + checksummed (served by default)
    wwmod.py               pads a module and sets the WW30 checksum
  tools/
    wwdump.py              host side: receives a dump over USB serial
    test/test_dump.py      runs dump.bin in an 8086 emulator, end to end
```

## How the bus engine works

The 8088 runs whatever it reads from our 32 KB window at `0x80000`. The RP2350
never executes that code; it only has to put the right byte on AD0-7 in time.
All of that is done by PIO and DMA, so the ARM cores stay free.

| State machine | Where | Job |
|---|---|---|
| `ww_lookup` | PIO2 SM0 | At every ALE fall, turns A0-A14 into a pointer into the ROM table (memory cycles) or the port table (I/O cycles) and pushes it to DMA. |
| DMA "addr" channel | | Copies each pointer into the "data" channel's READ_ADDR trigger. |
| DMA "data" channel | | Copies the 16-bit table entry into `ww_drive`'s TX FIFO. |
| `ww_drive` | PIO0 SM0 | Decodes the cycle (A15-A19, IO/M, the entry's "ours" bit), waits a fixed time, checks /WR, and on a read of ours drives AD0-7. |
| `ww_xcvr` | PIO1 SM0 | Owns the 74LVC4245's DIR pin (GPIO40, outside PIO0's GPIO0-31 window); turns it around on request from `ww_drive`. |
| `ww_write` | PIO2 SM1 | Captures writes to memory at `0x80000`+ and all I/O writes into a DMA ring buffer. |

Table entries are 16 bits: the data byte plus bit 8 = "answer this read".
Every ROM-table entry has bit 8 set; port-table entries have it only for ports
claimed with `ww_bus_set_port()`. The tables are 64 KB aligned so the pointer
is just `(table_base_high16 << 16) | (A0-A14 << 1)`.

### Timing (150 MHz RP2350, 5 MHz 8088)

t = 0 is ALE's falling edge:

| Time | Event |
|---|---|
| ~20 ns | all state machines see ALE low and sample the address |
| ~50 ns | lookup pointer pushed; DMA fetches the entry |
| ~200 ns | `ww_drive` checks /WR (fixed delay `WR_SETTLE`) |
| ~255 ns | transceiver turned around; AD0-7 driven |
| ~440 ns | 8088 samples the data (start of T4) |
| ~495 ns | AD0-7 released, transceiver back to listen |
| ~640 ns | next T1 begins |

The knobs are at the top of `ww_bus.pio`: `WR_SETTLE`, `HOLD_LOOPS`,
`HOLD_DELAY` (all in 6.67 ns PIO cycles).

### Simulation

`tools/bus_sim.py` runs the assembled PIO code (from the build directory's
`ww_bus.pio.h`) cycle by cycle against a model of the 8088 bus, with random
reads, writes, I/O, idle states and DMA latency, and checks the data at the
8088's sample point, bus contention, transceiver ordering, write capture and
lookup/drive lockstep.

```
python3 tools/bus_sim.py build/ww_bus.pio.h --cycles 20000
python3 tools/bus_sim.py build/ww_bus.pio.h --dma 16 16     # slow-DMA margin
```

Current results: passes with DMA latency anywhere from 3+3 to 16+16 cycles
(real RP2350 DMA is a few cycles). It fails with a wait state on our cycles,
as expected; see "Open questions".

The bus model comes from the 8088 data sheet, not from measurement. Replace
its numbers with logic-analyser measurements at bring-up.

## Building

Needs the Pico SDK (tested with 2.1.1), CMake, and the Arm GNU toolchain.

```
# macOS: brew install cmake; brew install --cask gcc-arm-embedded
git clone -b 2.1.1 https://github.com/raspberrypi/pico-sdk.git
cd pico-sdk && git submodule update --init && cd ..
export PICO_SDK_PATH=$PWD/pico-sdk

cd firmware/rp2350
mkdir build && cd build
cmake ..                                          # empty window (reads 0xFF)
cmake -DWW_ROM_IMAGE=/path/to/printer_option.bin ..   # serve a ROM image
make -j
```

Flash `build/wheelwriter_interface.uf2` by holding BOOT while plugging in
USB and copying the file to the drive that appears. The log is on the USB
serial port (`screen /dev/tty.usbmodem* 115200`).

No button needed once the board is running this firmware: opening its
serial port at 1200 baud reboots it into the bootloader, and the drive
appears. Close `wwterm` (or anything else using the port) first:

```
stty -f /dev/cu.usbmodem* 1200        # macOS
stty -F /dev/ttyACM0 1200             # Linux
```

`picotool load -f -x wheelwriter_interface.uf2` does the same in one step
(reboot, flash, run). The BOOT button is only needed for a board with no
firmware, or one that has crashed so badly USB no longer answers.

IBM's option ROM is copyrighted: keep the image file out of the repository.

## Bring-up checklist

1. Before fitting the Pico: cable meter checks (5 V on J1-7/8/9/11 and J2-2/6,
   ground on J1-2/4/6).
2. Flash with an empty window. Power the typewriter: it must boot normally
   (nothing claims the bus; reads of `0x80000` return 0xFF).
3. Logic analyser on ALE, /WR, AD0, GPIO40 (DIR): measure ALE fall to the
   start of T4 for a cycle, and look for wait states. Adjust the timing knobs.
4. Flash with the IBM option ROM. Code+5 should enable the printer option.
   (Printing also needs the Centronics port emulation on 0x330/0x331, next.)

## Dumping memory (the dump module)

By default the firmware serves `module8088/dump.bin`. The WW30 boot ROM finds
it at `0x80000`, checks its header and checksum, and far-calls it during
boot. It copies memory regions out byte by byte through a mailbox in our
window; the RP2350 captures those writes and streams them to the host.

```
pip install pyserial
python3 tools/wwdump.py                        # default: all of 1 MB except our window
python3 tools/wwdump.py --regions 4000:1000    # hex SEGMENT:PARAGRAPHS (64 KB here)
```

Start the tool, then switch the typewriter on. Each region is saved as
`dump/mem_XXXXX-YYYYY.bin` and checked (byte count, and the 8088's own sum
against ours); `dump/memory.bin` holds everything in one 1 MB image for
Ghidra, and the tool lists every option-module header it finds.

- A full 1 MB dump takes roughly 12-15 s at boot (about 11 µs per byte on a
  5 MHz 8088). If the typewriter resets partway through (a watchdog), dump
  smaller regions per boot.
- Flow control: the module reads a FLOW byte in our window before every 16
  bytes; the RP2350 sets it to 00 when its capture ring is filling up. If
  FLOW stays 00 for about half a second the module stops waiting (so the
  typewriter still boots) and the tool reports the gap.
- Lines like `log mem 80000 aa` are the boot ROM's own RAM test on our
  header. They prove the boot ROM is scanning our window.
- Rebuild the module after editing it:
  `nasm -f bin -o dump.raw dump.asm && python3 wwmod.py dump.raw dump.bin`.

`tools/test/test_dump.py` runs the whole path without hardware: dump.bin in
an 8086 emulator, called the way the boot ROM calls it, its window writes
through the RP2350's parser (`ww_dump.c`, compiled for the host) and then
`wwdump.py --replay`, and compares every dumped byte with the emulated
memory. It also tests a rewritten region list and stuck flow control.

## USB keyboard mode (rpc module)

With the rpc module served (`-DWW_ROM_IMAGE=rpc`), the board can also act as
a USB keyboard: it enumerates as a composite device, the usual serial console
plus a "Wheelwriter Keyboard" (HID boot keyboard), and types each key you
press on the typewriter into whatever computer it is plugged into.

| On the typewriter | Mode |
|---|---|
| Code+3 | USB keyboard, full duplex: the typewriter types on paper too |
| Code+2 | USB keyboard, half duplex: only the computer gets the keys |
| the same combination again | back to normal |

Code+3 and Code+2 switch directly between the two. The serial command
`usbkbd off|full|half` does the same, and `usbkbd` alone reports the mode.
Each change is reported as `#M usbkbd full` (or `half`, `off`); `#K` lines
are still printed for every key. Turning the mode off restores whatever
`halfduplex` was set to.

Code+1 is left to the typewriter: it turns its own Spell Check on and off.
Spell Check beeps at misspelled words in full duplex, because the typewriter
sees the keys; turn it off with Code+1 before Code+3, or use half duplex.
(In keyboard mode Code+1 goes to the computer as Command+1.)

How it works: the rpc module swallows the keys listed in a small hotkey table
at `8000:7E71` (four AL, key-code pairs, written by the board at start-up), so
the typewriter never acts on Code+3 and Code+2 itself. Half duplex is the
existing swallow bit at `8000:7E70`; bit 1 there, set in keyboard mode,
swallows every Code combination. On the RP2350, `ww_rpc.c` maps keys to
USB key codes and `ww_usbkbd.c` sends them from TinyUSB's own task.

Keys map to a US layout. Characters go through as typed (Shift applied by
the typewriter); Return = Enter, Tab = Tab, Correct and Backspace =
Backspace, arrows = arrows.

The typewriter lacks nine ASCII characters and has nine of its own, so its
own stand in for them, paired on one key the way they are on a Mac keyboard:

| Typewriter key (plain / Shift) | Types |
|---|---|
| ½ / ¼ | `{` / `}` |
| ² / ³ | `<` / `>` |
| § / ¶ | `\` / `\|` |
| ± / ° | `` ` `` / `~` |
| ¢ (Shift+6) | `^` |

In keyboard mode the Code key belongs to the computer (the rpc module
swallows every Code combination, so the typewriter runs none of its own Code
functions):

| On the typewriter | Sends |
|---|---|
| Code+letter or other key | Command+key (Shift too if held). `usbkbd code ctrl` makes it Control+key (Linux, Windows, terminals); `usbkbd code cmd` switches back |
| Code+7, Code+8, Code+9 | Control, Option, Command for the next key; they stack, and pressing one again cancels it |
| Code+0, then 1-9, 0, -, = | F1-F12 |
| Code+Correct | Escape |
| Code+Backspace | forward Delete |
| Code+Left, Right, Up, Down | Home, End, Page Up, Page Down |

Each latch change is reported as `#M usbkbd next: option command` (or
`(none)`). A Mac's fn key is handled inside the keyboard, so instead of fn
the board sends the keys fn would produce.

Notes:
- The USB serial port keeps its name, so the host tools find it as before.
- The first time it is plugged in, macOS may open Keyboard Setup Assistant to
  identify the new keyboard; choose ANSI (or just close it).
- Don't use Wheelwriter Writer's "Typewriter keys" capture at the same time
  as this mode in that app, or each key arrives twice.
- Bluetooth: the RP2350B-Plus-W has a CYW43439 radio (GPIO36-39, clear of the
  bus pins), so a Bluetooth keyboard transport can sit beside `ww_usbkbd.c`
  later.

## Open questions

- **Wait states.** If the main board stretches option-bus cycles, the 8088
  samples later than the model assumes and `HOLD_LOOPS` must grow (or the
  drive should follow the bus clock).
- **Main-board buffer turnaround.** When the main board's data buffer stops
  driving outward at the start of a read decides how early we may drive.
  The current drive starts ~255 ns after ALE falls, well into T2.
