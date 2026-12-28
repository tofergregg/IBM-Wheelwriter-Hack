# Wheelwriter 30 Series II: typewriter print services (INT 6Bh) and how the IBM printer module uses them

First pass, 2026-12-14. Sources: `re/ww30-memory.bin` (the 1 MB dump; X701 code is at 4000:0000) and `re/printer_option_copy.bin` (the IBM module; served at 8000:0000, so module offset N is 8000:N). Load `ww30-memory.bin` in Ghidra as x86 Real Mode at base 0000:0000. Load the module separately at 8000:0000.

Confidence: **solid** means read directly from the code; **likely** means inferred from how the IBM module uses the function; **?** means not decoded yet.

## The INT 6Bh dispatcher (4000:1528)

- **Entry:** `INT 6Bh` with the function number in AH. Values of 11h and up go to `INT 3Bh` (error). **solid**
- **Data segment:** X701's variables live at segment 0600h (physical 6000h); `[xxxx]` below means 0600:xxxx. **solid**
- **Jump table:** 4000:1599, 17 words, indexed by AH. **solid**
- **Gate:** if mode byte `[0AC9]` has bit 7 set, a function only runs if its bit is set in the mask word at 4000:15BB (F87Fh). Otherwise the call returns AL=0, BX=carrier position. The mask blocks AH=07–0Ah, so bit 7 of `[0AC9]` acts as an "inhibit printing and movement" flag. **solid**
- **Asynchronous execution:** most functions only queue work. After the call returns, the dispatcher starts the mechanism queue (call 4000:26AE) if it is idle. Use AH=06, AL=02 to wait for completion. **solid**

## Function map

| AH | Address | What it does | Inputs, outputs | Conf. |
|---|---|---|---|---|
| 00 | 4000:15BD | Initialize the print engine: clears 194h bytes of state at `[0AC7]` and sets defaults | none | solid |
| 01 | 4000:1AB1 | Waits for ready, then sends a two-command reset sequence to the mechanism (codes 01h and 30h through 4000:2A04/2B1B). Probably "restore" or "home" | IBM uses AX=0100 after mode changes | likely |
| 02, 03 | 4000:2B17 | No operation (`ret`) | | solid |
| 04 | 4000:269B | Position registers: AL=0 stores BX into `[0C04 + 2*CX]`, AL≠0 reads it into BX. Index 0 is the vertical position (AH=0A updates `[0C04]`/`[0C06]`) | CX = register, BX = value | solid |
| 05 | 4000:2B18 | Returns AL=0 | | solid |
| 06 | 4000:198B | Synchronization (see the AL subfunctions below) | | solid |
| 07 | 4000:1AF8 | **Print one character** (see below) | AL, CL, CH, DH in; BX = new carrier position | likely |
| 08 | 4000:208B | Print-related; looks like the erase/backspace path (same entry checks as 07) | ? | ? |
| 09 | 4000:222E | **Move the carrier** (see below) | AL, CX in; BX = new position | solid |
| 0A | 4000:2598 | **Paper feed:** moves the paper by DX units. AL bit 7 = 0 subtracts from `[0C04]`/`[0C06]`, 1 adds. DX=0 does nothing. IBM uses AX=0A00 and 0A80 | AL, DX | likely |
| 0B | 4000:1A83 | Mode byte `[0AC9]`: CL=0 clears the bits in AL, CL=1 sets them, CL=2 stores AL. Returns AL=`[0AC9]`, AH=`[0ACA]`, BX=carrier position `[0AC7]`, CH=`[0BE2]` | AL, CL | solid |
| 0C | 4000:1A07 | Callback hook: AL=3 stores ES:BX at `[0C42]`/`[0C44]` and sets `[0BDC]` bit 0; AL=0 clears it | AL, ES:BX | solid (purpose ?) |
| 0D | 4000:1A3B | `[0C50]`: AL=1 sets it to BX, AL=0 resets it to 3 | | solid (purpose ?) |
| 0E | 4000:1A5F | **Character width:** returns the escapement for a character (reads settings through `INT 3Ah` AH=05 and printwheel flags `[0ACA]`). IBM calls it with AL = the EBCDIC character and uses the returned AH as that character's advance, which is what proportional wheels need | AL in, AH out | likely |
| 0F | 4000:177B | Printwheel initialization: steps the wheel while reading port C9h, sets printwheel flags in `[0ACA]` | | likely |
| 10 | 4000:1A52 | Sets `[0C55]`, `[0C57]`, `[0C59]` from BX, DX, CX (defaults 6, 10h, 2, set by AH=00). Probably timing parameters | | solid (purpose ?) |

AH=06 subfunctions, by AL:

| AL | Effect |
|---|---|
| 1 | Waits until `[0BDC]` bit 1 is set (engine ready) |
| 2 | Waits until the queued work has finished (`[0BD8]` bit 3) |
| 3 | `[0C40]` = BL |
| 4 | Waits until `[0BD3]` bit 5 clears |
| 5 | `[0C02]` = BL (AH=00 sets it to 10h) |

IBM uses AX=0602 37 times, so wait-until-done is the usual pattern.

## Printing a character: AH=07

From the IBM module's print routine at 8000:5916–5BB8:

| Register | Meaning |
|---|---|
| AL | **An EBCDIC character (code page 500)**, not a printwheel position. With DH bit 6 clear, the firmware translates it with `INT 3Ah` AH=05 (4000:1C57) into a wheel position plus a second byte, kept in `[0C46]`/`[0C47]`. With DH bit 6 set, AL is used as a raw wheel position and DL becomes the second byte (4000:1C63); that byte's meaning is **?** (perhaps strike force). **EBCDIC 40h is space.** Confirmed on hardware 2026-12-14: AH=07 with raw wheel codes and DH=80h hung the typewriter. |
| CL | **Escapement** after printing, in horizontal units. The module uses `[24C]` (the pitch), capped at 0Eh. **FFh means "use the printwheel's own width"**, which the firmware looks up the same way as AH=0E. |
| CH | 1 = print **without advancing**: the firmware forces CL=0 (4000:1B11). This is used for the first half of a two-part character; the second part is printed normally. |
| DH | Attributes. Bit 7 set means "use DH as given"; with bit 7 clear the firmware uses the current mode byte instead (4000:1B02). Bit 4 = escape to the **left** (printing right to left). The module also sets bit 0 for its emphasis modes and bits 2 or 3 for its underline modes (exact meaning **?**). |
| returns BX | New carrier position. The module keeps it in `[236]`. |

AL=40h with CH=0 and CL=n is used to move the carrier by n units (up to 0Eh) without printing (8000:58D9 and 5907). DH=80h moves right, 90h moves left. 40h is the EBCDIC space, so this "prints" a space of width n.

## Moving the carrier: AH=09

From 4000:222E, read directly:

| Register | Meaning |
|---|---|
| AL bit 1 = 1 | **Absolute:** CX is the target position. The firmware converts it to a relative move, working out the direction from the current position `[0AC7]`. |
| AL bit 1 = 0 | **Relative:** CX is the distance, and **AL bit 0** gives the direction: 1 = right, 0 = left. |
| returns BX | New carrier position. |

The module uses AX=0901 and 0900 for moves of more than 0Eh units, and AH=07 with AL=40h for shorter ones (8000:58BB). It uses **AX=0902, CX=01A4h, an absolute move to position 420**, at the end of the routine at 8000:57F3.

**Units:** the pitch value `[24C]` is capped at 0Eh, and 10 pitch would be 12 units if a unit is 1/120 inch. That fits, but isn't confirmed. If it holds, position 420 is 3.5 inches from the carrier's zero point.

## The "move to the middle" quirk

8000:57F3 always finishes with that absolute move to position 01A4h (8000:5862–5868). The module calls this routine from several places: 8000:1DDF, 1E0E, 2510 and 253C, which check state codes 18h/20h/21h at offset 28h of the module's state block and look like ready/not-ready handling (**likely**); and 8000:5D90 and 504D/505B. It also reaches it from 8000:586F, through 58B7. 8000:586F is called from 8000:2EA6, 2F34, 32B6, 3913, 5369, 540C and 5CD9.

So the trip to the middle at the start of each job is this routine running. 01A4h is probably a parking or viewing position. What remains is to find which of those callers runs at the start of a job on our board but not with the real card. The function also writes 7Bh or 73h to port 0x331 when a flag at offset 3Ah of the module's state block is 1. Those values have never appeared in our logs, so that flag is 0 on our board.

## Printwheel positions: the same as the Wheelwriter 6

The `asciiTrans[]` table in `GIS_Project/WheelwriterControlNano_GIS/WheelwriterControlNano_GIS.ino` (from the Wheelwriter 6 project) gives the same printwheel positions the Wheelwriter 30 uses. **solid**

Evidence:
- **A 256-entry EBCDIC-to-printwheel table in the dump.** It sits at **0000:0D22** in RAM, indexed by EBCDIC code (a–i at 81h–89h, j–r at 91h–99h, s–z at A2h–A9h, A–I at C1h–C9h). It agrees with `asciiTrans[]` on **82 of 83** characters that both tables define. The one difference is EBCDIC 5Ah, which maps to 40h. `asciiTrans[]` has 40h as `]`, and 5Ah is `]` in EBCDIC code page 500 (it's `!` only in code page 037). So that difference is about which EBCDIC code page is in use, not about the codes.
- **The firmware's range check.** AH=07 rejects any code of 61h or above (4000:1BE2), so the valid codes are 00h–60h. That is 96 petals, which matches the highest code in `asciiTrans[]`, 60h (`e`).

Those are **wheel positions**. AH=07 itself takes **EBCDIC** characters (code page 500, which is the only code page that matches the RAM table on all 85 characters) and does the translation to wheel positions in firmware. So `asciiTrans[]` is what the firmware's translation produces, and the RPC firmware sends EBCDIC to AH=07. The raw wheel positions remain useful with DH bit 6 set, once the second byte (DL) is understood.

## Line spacing

Measured on hardware and traced in the ROM, 2026-12-14.

- **Horizontal unit:** 1/120 in, confirmed (12-pitch wheel, 10 units per character). **solid**
- **Half-line:** INT 6Bh AH=0B returns CH = the half-line in vertical units. The WW30 returned CX=1000h, so CH = 16. The keyboard firmware saves this byte at 0600:0EB6 (F000:6590 and others). **solid**
- **Line spacing:** F000:5DBB stores the line feed in `[0FB8]` as 2 × CH for single spacing, 3 × CH for 1½, 4 × CH for double and 6 × CH for triple, chosen by bits of `[0AAC]`. F000:5AD8 uses it as DX for AH=0A on Return. Single spacing is therefore **32 units**. **solid**
- **Vertical unit:** 24 units measured 33.67 mm over 11 feeds, so one unit is about 0.128 mm (about 1/200 in). By the ROM's figure, 32 units is a standard line, about 1/6 in (paper slip makes the measurement slightly short). Treat the unit as nominally 1/192 in. **likely**
- The Wheelwriter 6 bus sketch sends 16 for a Return; that is a bus count, not an INT 6Bh unit.

## The keyboard: INT 4Ah

Traced 2026-12-14. **solid** unless marked.

- **Hardware:** keys arrive as bytes on **port EFh**, on interrupt line 4 (INT 7Ch, handler 4000:03D1). The handler stores each byte in a ring buffer at 0600:0C72–0CB1 (write pointer `[0C63]`, read pointer `[0C65]`, both counting down). Bit 7 of the byte is the key release.
- **Service:** **INT 4Ah** (4000:009E; its vector is set from the table at E000:0700). By AH:
  - 00: take the next key. Returns AX=2000h when the buffer is empty. Otherwise the raw code is translated through INT 3Ah AH=04 and AH=05, and the call returns AL = character code, AH = flags, BH = raw key code `[0C6D]`, BL = flags. It also handles typematic repeat through INT 6Ah, and Code-key and shift states in `[0C5B]`.
  - 01: returns `[0C5B]` in AX (state) and `[0C67]` in BX.
  - 02: sets `[0C5B]` = AL. 03: sets `[0C67]` = BX. 04 and 05: set and clear bit 3 of `[0C5C]`.
- **Who reads keys:** the typewriter's main code (F000:0120, F000:218A, E000:09DA and others) and the IBM printer module (11 calls, e.g. 8000:1E53). The module takes over INT 4Ah AH=00 while printing, which is why typing stops with the real card.
- **What AH=00 returns** (confirmed on hardware): **BH** = physical key code, bit 7 = release (only some keys report one). **AL** = the character in EBCDIC with Shift applied; 2Bh for a function or modifier key; 1Bh for a Code combination, with **BL** = the Code function value (Code+H gave 88h, Code+7 gave F7h). **AH** bit 1 = Shift held; bit 5 = the buffer is now empty (also set when the last key is returned, so it does not mean "no key"; no key is AX=2000h, and the typewriter's own loop tests AL ≠ 0). Holding a key repeats it.
- **Key codes:** Space 47h, Tab 4Ah, Correct 4Fh, Backspace 50h, Return 55h, Up 56h, Left 57h, Down 6Dh, Right 6Fh, Shift 5Fh, Code 67h.
- **Layout table:** 0000:0E22 in RAM (ROM copy at 4000:0D4D, which differs in a few symbol positions): 128 EBCDIC bytes, key codes 00h–3Fh unshifted then 40h–7Fh shifted; 00 = not a character key.
- **Capture:** the rpc module (version 2) hooks INT 4Ah, keeps the original in vector F8h, passes every call through, and writes AX and BX of every key that AH=00 returns (AL ≠ 0, or AH bit 5 clear) into the window at 8000:7E60. The board prints them as `#K` lines.

## INT 6Ch: not decoded yet

The handler at 4000:7E7A handles AH=FFh, FEh and FDh as special cases and otherwise tests individual bits of AH (80h, 40h, 20h, 08h, 04h, 01h). The IBM module calls it with AX=4000h, 6000h and 8000h and a single-bit mask in BX (0100h, 0200h, 0800h). That looks like an event or semaphore service: AH selects the operation, BX the event bit. **?**

## What this means for our own module

- **Print a character:** AH=07, with AL = EBCDIC character, CL = FFh (the wheel's own width) or a fixed escapement, CH=0, DH=80h. Then AH=06, AL=02 if we need to wait.
- **Microspacing:** AH=09 with AL=1 (right) or AL=0 (left) and CX = units. Or AH=07 with AL=40h and CL = units, for up to 14 units.
- **Absolute positioning:** AH=09, AL=2, CX = position.
- **Line feed and reverse feed:** AH=0A with DX = units.
- **Characters:** convert ASCII to EBCDIC code page 500 and pass it in AL to AH=07 with DH=80h; the firmware picks the wheel position.
- **Keystrokes:** hook INT 4Ah (see above).
