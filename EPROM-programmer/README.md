# Arduino Mega parallel memory programmer

This project reads older **5 V, x8 parallel EPROMs** and reads/writes:

| Profile | Capacity | Package covered by wiring below | Write method |
| --- | ---: | --- | --- |
| `sst39sf040` | 524,288 bytes (512 KiB) | 32-pin PDIP | 5 V flash byte programming, chip erase |
| `at28c256` | 32,768 bytes (32 KiB) | AT28C256-15PU, 28-pin PDIP | 5 V EEPROM, 64-byte page programming |
| `read` | User specified, up to 1 MiB | Requires adapter matching the exact chip | Read only; never sends write or ID commands |

No elevated programming voltage is needed for these two write targets. Older UV/OTP EPROM **writing is not implemented**. A 5 V read rating does not imply 5 V programming. This sketch does not support arbitrary EEPROM/flash parts, x16 chips, or serial memories.

The sketch and USB utility work without an SD card. Optional SD support saves and programs raw binary files on a FAT16/FAT32 card. The Mega only buffers 128 bytes, so images can be much larger than its RAM.

**Validation:** Both USB-only and SD-enabled sketches compile for the Mega 2560. The real sketch also runs in a bus simulator testing address mapping, write interlocks, command sequences, and EEPROM page boundaries. No physical programmer or chips were available: wiring, electrical timing and programming still need bench validation.

## Hardware

- Arduino Mega **2560**, 5 V logic, and a 32-pin ZIF socket.
- **74HCT245** octal bidirectional bus buffer, powered from 5 V. Use HCT, not HC. Older EPROMs can guarantee only TTL output levels, which do not necessarily satisfy the Mega's input-high specification. HCT accepts TTL and restores full logic levels.
- 100 nF ceramic bypass capacitor at each memory/buffer supply, plus approximately 10 µF at the socket supply.
- 10 kΩ pull-ups to 5 V on `/CE`, `/OE`, `/WE`, and the 245's `/OE`. These hold outputs/writes disabled while the Mega resets. 10 kΩ pull-down on buffer DIR is also recommended.
- Regulated 5 V supply, common ground. USB power is suitable if the total load stays within the board/USB budget. Do not tie an external 5 V supply to USB 5 V without an appropriate power arrangement.
- A write-arm jumper connecting **A5 to ground**, removed for ordinary EPROM reading. A5 is a digital input with an internal pull-up.
- Optional: a DPDT write-enable switch. One pole selects socket `/WE` between Mega A2 (write enabled) and 5 V (write protected); the other connects A5 to ground only in the write-enabled position. This provides hardware write protection as well as the firmware interlock. A sense jumper alone is only a firmware interlock.
- Optional 5 V-compatible SD module with a regulator and logic level translation. A bare SD card uses 3.3 V and must not receive 5 V SPI signals.

**Turn off/disconnect all power before inserting a chip, changing adapters or rewiring.** Power the Mega, buffer and target together; do not drive an unpowered target. The firmware leaves the address bus driven and does not control target power. Check socket 5 V and ground with a meter before inserting memory. Use short wiring and verify the notch/pin-1 orientation.

### Logical bus connections

Mega pin numbers here are Arduino header labels. A0–A5 mean analog-header pins used digitally; memory A0–A19 are separate address signals.

| Logical signal | Mega pin(s) |
| --- | --- |
| Memory D0–D7 | D22–D29, in order, **through the 74HCT245** |
| Memory A0–A19 | D30–D49, in order |
| Memory `/CE` | A0 |
| Memory `/OE` | A1 |
| Memory `/WE` (flash/EEPROM only) | A2, through optional write-enable switch |
| 245 DIR | A3; LOW = memory to Mega, HIGH = Mega to memory |
| 245 `/OE` | A4 |
| Write-arm sense | A5, grounded to enable writes/flash ID |
| Ground | Shared by Mega, memory, 245, SD module |

Connect Mega D22–D29 to the 245 **A-side**, and memory D0–D7 to its **B-side**. Do not also wire the data bus directly to the Mega. On a standard DIP20 74HCT245: DIR=1, `/OE`=19, VCC=20, GND=10; A0–A7=2–9; B0–B7=18–11. Check your buffer's datasheet. Tie unused target address inputs to defined levels if building a smaller dedicated adapter; unused Mega address outputs may be left unconnected.

The sketch uses AVR ports directly for speed: D22–29=PORTA; D30–37=PORTC; D38=PD7; D39–41=PG2..0; D42–49=PL7..0. Do not attach other peripherals to these pins or change pin assignments without updating the port code. The SD SPI pins D50–53 remain free.

### ZIF wiring and adapters

The following table gives **chip pin numbers**, top view, notch upward. Wire the main ZIF for the SST39SF040 column. Build a separate 28-to-32-pin adapter for the AT28C256, translating each signal to the SST socket's corresponding signal. For example, EEPROM pin 1 (A14) goes to ZIF 29, pin 27 (`/WE`) to ZIF 31, and pin 28 (VCC) to ZIF 32. Do not insert a 28-pin chip directly into the flash-wired socket.

The last two columns are examples of older EPROM read adapters, not programming profiles. Exact manufacturer/part datasheets take precedence. PLCC packages need different adapters.

Memory A0–A18 below are address signals; the Mega connections are digital header pins D30–D48. Mega A0–A2 in the control rows are analog-header pins used digitally. Data connections pass through the 74HCT245 buffer.

| Signal | Mega pin | SST39SF040 PDIP32 | AT28C256 PDIP28 | AT27C256R PDIP28 read | AT27C010 PDIP32 read |
| --- | --- | ---: | ---: | ---: | ---: |
| A0 | D30 | 12 | 10 | 10 | 12 |
| A1 | D31 | 11 | 9 | 9 | 11 |
| A2 | D32 | 10 | 8 | 8 | 10 |
| A3 | D33 | 9 | 7 | 7 | 9 |
| A4 | D34 | 8 | 6 | 6 | 8 |
| A5 | D35 | 7 | 5 | 5 | 7 |
| A6 | D36 | 6 | 4 | 4 | 6 |
| A7 | D37 | 5 | 3 | 3 | 5 |
| A8 | D38 | 27 | 25 | 25 | 27 |
| A9 | D39 | 26 | 24 | 24 | 26 |
| A10 | D40 | 23 | 21 | 21 | 23 |
| A11 | D41 | 25 | 23 | 23 | 25 |
| A12 | D42 | 4 | 2 | 2 | 4 |
| A13 | D43 | 28 | 26 | 26 | 28 |
| A14 | D44 | 29 | 1 | 27 | 29 |
| A15 | D45 | 3 | — | — | 3 |
| A16 | D46 | 2 | — | — | 2 |
| A17 | D47 | 30 | — | — | — |
| A18 | D48 | 1 | — | — | — |
| D0 | D22 (via 74HCT245) | 13 | 11 | 11 | 13 |
| D1 | D23 (via 74HCT245) | 14 | 12 | 12 | 14 |
| D2 | D24 (via 74HCT245) | 15 | 13 | 13 | 15 |
| D3 | D25 (via 74HCT245) | 17 | 15 | 15 | 17 |
| D4 | D26 (via 74HCT245) | 18 | 16 | 16 | 18 |
| D5 | D27 (via 74HCT245) | 19 | 17 | 17 | 19 |
| D6 | D28 (via 74HCT245) | 20 | 18 | 18 | 20 |
| D7 | D29 (via 74HCT245) | 21 | 19 | 19 | 21 |
| `/CE` | A0 (D54) | 22 | 20 | 20 | 22 |
| `/OE` | A1 (D55) | 24 | 22 | 22 | 24 |
| `/WE` | A2 (D56), through optional write-enable switch | 31 | 27 | — | — |
| VCC = 5 V | 5V | 32 | 28 | 28 | 32 |
| GND | GND | 16 | 14 | 14 | 16 |
| Additional read-mode connections | — | — | — | VPP pin 1 to 5 V | VPP pin 1 and `/PGM` pin 31 to 5 V; pin 30 NC |

For AT27C010, the adapter must **disconnect ZIF 1 (flash A18)** and **ZIF 31 (flash `/WE`)** from EPROM pins 1 and 31, then connect those EPROM pins to 5 V. For AT27C256R, its VPP pin 1 connects to 5 V, not to any address/control line. Do not use the AT28C256 adapter for a 27C256: their pin 1 and pin 27 functions differ.

Other 2764/27128/27256/27512/27C020/27C040/27C080 parts can be read through a suitable logical-bus adapter after checking their exact datasheets. Size alone never selects the correct pinout. Some older devices require additional supplies even for reading and are outside this design. Common capacities:

| Organization | Bytes for `--size` |
| --- | ---: |
| 8K × 8 | 8192 |
| 16K × 8 | 16384 |
| 32K × 8 | 32768 |
| 64K × 8 | 65536 |
| 128K × 8 | 131072 |
| 256K × 8 | 262144 |
| 512K × 8 | 524288 |
| 1M × 8 | 1048576 |

## Upload and USB file transfer

Open `MegaEPROM/MegaEPROM.ino` in Arduino IDE, select **Arduino Mega or Mega 2560 / ATmega2560**, select its USB port and upload. SD is disabled by default, so no additional Arduino library is needed.

With Arduino CLI, from this project directory:

```sh
arduino-cli compile --fqbn arduino:avr:mega MegaEPROM
arduino-cli upload --fqbn arduino:avr:mega --port /dev/cu.usbmodemXXXX MegaEPROM
python3 -m venv .venv
.venv/bin/python -m pip install -r requirements.txt
.venv/bin/python tools/eprom.py --list-ports
```

Replace `/dev/cu.usbmodemXXXX` in examples with your actual port (on Windows it will look like `COM4`). Close Arduino Serial Monitor before using the Python utility. Global options `--port`, `--chip` and `--size` go **before** the command.

### Read/save an older EPROM

Remove the write-arm jumper, fit the correct read adapter, then:

```sh
.venv/bin/python tools/eprom.py --port /dev/cu.usbmodemXXXX --chip read --size 32768 read original.bin
.venv/bin/python tools/eprom.py --port /dev/cu.usbmodemXXXX --chip read --size 32768 verify original.bin
```

`read` saves every byte to a raw `.bin` file, including zero and FF bytes. It refuses to overwrite an existing file. A failed transfer can leave a partial file: remove/rename it before retrying. `verify` compares the file against every byte read from the chip. For an important original, make a second independent dump and compare files; all FF data can mean either blank memory or incorrect wiring.

### Program SST39SF040

Fit the SST flash, enable the write switch/jumper, and check its ID first. Manufacturer/device ID must be **BF B7**. ID mode uses writes to the command interface but does not change stored data. Never run this on an EPROM adapter.

```sh
.venv/bin/python tools/eprom.py --port /dev/cu.usbmodemXXXX --chip sst39sf040 id
.venv/bin/python tools/eprom.py --port /dev/cu.usbmodemXXXX --chip sst39sf040 read flash-backup.bin
.venv/bin/python tools/eprom.py --port /dev/cu.usbmodemXXXX --chip sst39sf040 program firmware.bin --erase
```

**`--erase` destroys the entire flash's previous contents.** The image must be exactly 524,288 bytes. For a smaller image, add `--pad` to deliberately fill the rest with FF. Padding appends bytes starting at file offset 0; it does not mirror ROM contents or relocate them. Arrange a ROM image at the address your target system expects before programming.

Without `--erase`, the full-image tool requires a completely blank flash and refuses to proceed otherwise. Erase is never implicit. The firmware separately checks the ID before writing, checks for illegal 0-to-1 flash bit transitions, polls completion, and verifies each block. The USB utility performs another complete verification after programming. Reset/power loss can leave a partially programmed part; erase and program again.

### Program AT28C256-15PU

Power down, swap to the **AT28C256 adapter**, power back up and enable writes:

```sh
.venv/bin/python tools/eprom.py --port /dev/cu.usbmodemXXXX --chip at28c256 read eeprom-backup.bin
.venv/bin/python tools/eprom.py --port /dev/cu.usbmodemXXXX --chip at28c256 program eeprom.bin
```

Use a 32,768-byte file, or add `--pad` to fill the remainder with FF. EEPROM overwrites existing bytes in either direction; it needs **no separate erase** and `--erase` is rejected. Changed pages are written in groups of up to 64 bytes without crossing a page boundary. Unchanged pages are skipped. The AA/55/A0 software data-protection sequence is issued before each changed page, allowing protected writes and leaving software data protection enabled. The sketch intentionally does not disable protection or use high-voltage chip erase. AT28C256 does not have the SST software-ID command; device selection and correct adapter wiring are your responsibility.

After programming either target, remove the write-arm jumper or return the switch to write-protected.

## Optional SD card

Use a FAT16/FAT32-formatted card (exFAT is not supported by the standard SD library). On a **5 V-compatible, level-shifted module**:

| SD module signal | Mega |
| --- | --- |
| MISO / DO | D50 |
| MOSI / DI | D51 |
| SCK / CLK | D52 |
| CS | D53 |
| VCC | Per module specification (5 V only for a module designed for 5 V) |
| GND | GND |

Install the **SD library by Arduino**, change the sketch's `#define ENABLE_SD 0` to `1`, and upload again. Or compile with:

```sh
arduino-cli lib install SD
arduino-cli compile --fqbn arduino:avr:mega --build-property 'compiler.cpp.extra_flags=-DENABLE_SD=1' MegaEPROM
```

The supplied utility can command SD operations:

```sh
# Save a 32 KiB EPROM directly to SD (new file only).
.venv/bin/python tools/eprom.py --port /dev/cu.usbmodemXXXX --chip read --size 32768 sd-save DUMP.BIN

# Copy an exactly 512 KiB image called FLASH.BIN to SD using your computer first.
.venv/bin/python tools/eprom.py --port /dev/cu.usbmodemXXXX --chip sst39sf040 sd-program FLASH.BIN --erase

# Or program an exactly 32 KiB EEPROM image from SD.
.venv/bin/python tools/eprom.py --port /dev/cu.usbmodemXXXX --chip at28c256 sd-program EEPROM.BIN
```

SD filenames are root-directory 8.3 names using letters, numbers and underscores, e.g. `ROM_01.BIN`. Dump refuses to overwrite a file. Before `sd-program --erase`, the host requests a complete file-read/size check before issuing erase. SD programming verifies each block and then rereads the whole file against the chip. A save also reopens the file and compares it against the whole chip. Errors/power loss can leave partial output; do not treat a failed command as a valid backup. The SD card is removable storage; do not remove it during an operation.

No computer is needed to move bytes once an SD operation starts, but this version still uses USB/Serial Monitor to select the operation. Buttons/display/startup automation are not included. Commands take time, especially a full flash dump or blank check; SD operations can take several minutes with per-byte final verification.

## Serial Monitor commands

115200 baud, newline ending. Boot defaults to `CHIP READ 32768`; power cycling never automatically writes. Success returns one `OK` line, data returns one `DATA` or `ID` line, and errors start with `ERR`. No unsolicited progress lines are emitted.

```text
PING
CHIP READ 32768
READ 0 16
BLANK
CHIP SST39SF040
ID
ERASE
CHIP AT28C256
SDDUMP DUMP.BIN
SDCHECK EEPROM.BIN
SDPROGRAM EEPROM.BIN
```

`READ address count`: decimal address and 1–128 bytes, within selected capacity. Reply: `DATA HEXBYTES CRC16`. `WRITE address HEXBYTES CRC16` writes 1–128 bytes; only enabled for the two write profiles with ARM grounded. CRC is CRC-16/CCITT-FALSE over **data bytes** (polynomial 0x1021, init 0xFFFF; `123456789` → 29B1), encoded as four hex digits. The Python utility creates/checks these automatically. Commands must be sent one at a time, waiting for each response; this is important while interrupts are briefly disabled for EEPROM page loads. Invalid or oversized lines are rejected before writing.

`BLANK` scans the whole selected capacity for FF. `ID`/`ERASE` are SST-only; erase includes a complete blank check. Firmware `WRITE` supports partial writes; the provided CLI uses full images. An error can occur after earlier bytes/pages were already written. Disconnect or reset is not an atomic rollback.

## Tests

```sh
python3 -m unittest discover -s tests -p 'test_*.py'
c++ -std=c++17 -Wall -Wextra -Werror -I tests/fake_arduino tests/firmware_sim.cpp -o /tmp/megaeprom-sim
/tmp/megaeprom-sim
```

The simulator executes the sketch with a model of the address/data bus and memory command state. It does not model real signal integrity, supply faults, busy timing or endurance. On hardware, begin with a backed-up/spare target, confirm flash ID, test a nonuniform image that exercises high addresses, power-cycle, and verify again. Use a scope/logic analyzer to confirm AT28C256 byte-load gaps stay below 150 µs. Programming must not be used to discover an unknown chip's pinout.

## Datasheet references

- [Microchip SST39SF010A/020A/040, DS20005022F](https://ww1.microchip.com/downloads/aemDocuments/documents/MPD/ProductDocuments/DataSheets/SST39SF010A-SST39SF020A-SST39SF040-Data-Sheet-DS20005022.pdf): pinout, software ID, program/erase sequences, DQ7 polling and completion races.
- [Microchip AT28C256 industrial, DS20006386B](https://ww1.microchip.com/downloads/aemDocuments/documents/MPD/ProductDocuments/DataSheets/AT28C256-Industrial-Grade-256-Kbit-Paged-Parallel-EEPROM-Data-Sheet-DS20006386.pdf): PDIP28 pinout, 64-byte pages, 150 µs byte-load limit and software-protected writes.
- [Atmel AT27C256R](https://www.microchip.com/content/dam/mchp/documents/OTH/ProductDocuments/DataSheets/doc0014.pdf) and [AT27C010](https://www.microchip.com/content/dam/mchp/documents/OTH/ProductDocuments/DataSheets/doc0321.pdf): example read adapter pinouts, VPP read connections and TTL outputs.
- [Arduino SD library](https://github.com/arduino-libraries/SD/blob/master/docs/api.md): Mega SPI wiring and file operations.
