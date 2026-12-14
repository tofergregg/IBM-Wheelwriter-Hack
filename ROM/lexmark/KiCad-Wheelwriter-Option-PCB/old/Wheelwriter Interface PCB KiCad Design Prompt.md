# Wheelwriter Interface PCB: KiCad Design Prompt

Nov 17, 2026 · @Christopher Gregg

*Paste everything below into an LLM that can produce KiCad files.*

You are an experienced PCB designer. Design a small two-layer PCB in KiCad 8 that connects a Raspberry Pi RP2350-based board to the option bus of an IBM/Lexmark Wheelwriter Series II typewriter, replacing the original IBM printer option card.

## Your task and deliverables

Produce a complete KiCad 8 project:

1. **Schematic** (`.kicad_sch`) with every net named as in this prompt (for example `AD0`, `A19`, `ALE`, `IO_M`, `WR_N`, `+5V_BUS`, `+3V3`, `GND`).
2. **PCB layout** (`.kicad_pcb`), two layers, passing DRC with no errors.
3. **Footprint and symbol choices** for every part, using KiCad's standard libraries where possible. Where a part needs a custom footprint (the Pico board, the 22-pin connectors), create it and state the dimensions you assumed.
4. **Bill of materials** (CSV) with manufacturer part numbers.
5. **Fabrication outputs:** Gerbers and drill files suitable for a common low-cost PCB service.
6. **A short design note** listing every assumption you made and every item from "Open items" that you could not resolve.

Do not guess silently. If something in this prompt is ambiguous or missing, ask before finalizing, or mark it clearly as an assumption.

## Background

The typewriter's main board exposes an option bus on two 22-pin ribbon connectors (44 lines). It is a buffered, multiplexed Intel 8088-style bus at 5 V TTL levels, running about 800 ns per bus cycle (5 MHz CPU clock):

- **AD0-AD7** carry the low address byte while ALE is high, then data for the rest of the cycle.
- **A8-A15** are plain address lines. **A16-A19** are multiplexed with status bits, so they are valid only while ALE is high.
- **ALE** pulses high for about 140 ns at the start of every cycle.
- **IO/M** is high on I/O cycles and low on memory cycles.
- **/WR** goes low on every write, memory or I/O. There is no separate read strobe: a selected cycle without /WR is a read.

Our board responds to two address ranges: a 32 KB read-only window at `0x80000-0x87FFF` (where the RP2350 serves a ROM image), and I/O ports `0x330-0x331`. On reads in those ranges the board must drive AD0-AD7; at all other times it must leave the bus alone.

The RP2350 does the timing-critical work in its PIO state machines. The PCB's job is clean, safe level translation between the 5 V bus and the 3.3 V RP2350, power, and connectors.

## Connectors and pinout

Use two 22-pin connectors, **J1 (bus connector 1)** and **J2 (bus connector 2)**, so the typewriter's existing flat cables plug straight in. The part is **Molex 39-53-2224** (Easy-On 5597 series FFC/FPC connector: 22 circuits, 1.25 mm pitch, right angle, top contact, slider (ZIF) actuator, through-hole solder tails 3.5 mm long). This is the part used on the working breakout test board; use exactly this part number, not a substitute with a different pitch or contact side. If KiCad's libraries have no footprint for it, build one from the Molex drawing for 39-53-2224, check pad pitch and the mounting pegs against the drawing, and tell me you did. Orient the cable openings the same way as on the test board, facing the board edge.

Add an identical second pair, **J3 and J4** (also Molex 39-53-2224), wired pin-for-pin in parallel with J1 and J2, so another option card can be stacked, as on the original card.

**J1**

| Pin | Net |  | Pin | Net |
| --- | --- | --- | --- | --- |
| 1 | A14 |  | 2 | GND |
| 3 | ALE |  | 4 | GND |
| 5 | ALE2 (copy of ALE; pass-through only) |  | 6 | GND |
| 7 | +5V\_BUS |  | 8 | +5V\_BUS |
| 9 | +5V\_BUS |  | 10 | J1\_10 (pull-up on main board; pass-through, optional spare GPIO) |
| 11 | +5V\_BUS |  | 12 | IO\_M |
| 13 | WR\_N |  | 14 | BUSCLK (1.25 MHz; optional spare GPIO) |
| 15 | GND |  | 16 | A19 |
| 17 | A18 |  | 18 | A17 |
| 19 | A16 |  | 20 | A15 |
| 21 | GND |  | 22 | J1\_22 (pass-through only) |

**J2**

| Pin | Net |  | Pin | Net |
| --- | --- | --- | --- | --- |
| 1 | J2\_1 (pass-through only) |  | 2 | +5V\_BUS |
| 3 | J2\_3 (pass-through only) |  | 4 | GND |
| 5 | J2\_5 (pass-through only) |  | 6 | +5V\_BUS |
| 7 | AD0 |  | 8 | AD1 |
| 9 | AD2 |  | 10 | AD3 |
| 11 | GND |  | 12 | AD4 |
| 13 | AD5 |  | 14 | AD6 |
| 15 | AD7 |  | 16 | GND |
| 17 | A8 |  | 18 | A9 |
| 19 | A10 |  | 20 | A11 |
| 21 | A12 |  | 22 | A13 |

Pass-through nets connect only between J1/J3 or J2/J4; nothing else on the board uses them unless noted as an optional spare.

## Circuit

**Microcontroller.** U1 is a Waveshare RP2350B-Plus-W module (RP2350B plus a CYW43439 wireless chip, USB-C on board). Mount it on two rows of 0.1 inch female headers so it can be removed, or as a footprint for direct soldering; provide both if practical. The RP2350 runs at 3.3 V and its pins are not 5 V tolerant, so every bus signal passes through a buffer.

**Data bus (bidirectional).** U2 is a 74LVC8T245 (TSSOP-24 or SOIC-24) between AD0 to AD7 and GPIO0 to GPIO7.

- VCCA = 3.3 V (Pico side, A pins to GPIO0 to GPIO7), VCCB = +5V\_BUS (bus side, B pins to the AD nets).
- DIR to GPIO26 with a 10 kΩ pull-down, so at reset the direction is B to A (bus to Pico, listen only).
- /OE to GPIO27 with a 10 kΩ pull-up to 3.3 V, so at reset the transceiver is disabled and the board never drives the bus before the firmware is ready.
- The firmware drives the bus only during read cycles aimed at the card's ROM window or ports. Timing is handled in PIO; the hardware just needs a fast, clean path.

**Address and control inputs (one direction, bus to Pico).** U3 and U4 are 74LVC245 (TSSOP-20 or SOIC-20) powered at 3.3 V; their inputs tolerate 5 V. DIR is tied so data flows from the bus side to the Pico side, and /OE is tied to GND.

| Net | Buffer | GPIO |
| --- | --- | --- |
| A8 to A15 | U3 channels 0 to 7 | GPIO8 to GPIO15 |
| A16 to A19 | U4 channels 0 to 3 | GPIO16 to GPIO19 |
| ALE | U4 channel 4 | GPIO20 |
| IO\_M | U4 channel 5 | GPIO21 |
| WR\_N | U4 channel 6 | GPIO22 |
| BUSCLK | U4 channel 7 | GPIO28 |

The data and address bits must stay on consecutive GPIOs as shown (GPIO0 to GPIO22), because the PIO program samples them as one contiguous block. Do not reorder them to simplify routing; reorder the buffer channels instead if needed, and tell me what you changed.

**Power.** The board is powered from +5V\_BUS. Feed it to the module's 5 V / VSYS input through a Schottky diode (for example SS14) or an ideal-diode IC so USB power plugged into the module cannot back-feed the typewriter. The module's 3.3 V output powers U2 VCCA, U3 and U4. If the module's 3.3 V regulator cannot supply this comfortably, add a small 3.3 V LDO (for example AP2112K-3.3) and say so.

**Decoupling.** 100 nF ceramic on every supply pin of U2, U3 and U4 (U2 has two), placed right at the pin; one 10 µF bulk capacitor on +5V\_BUS near the connectors and one on 3.3 V.

**Extras.**

- One status LED with resistor on a free GPIO (say which).
- A 2x10 0.1 inch header (J5) that breaks out GPIO0 to GPIO22, GPIO28 and GND for a logic analyzer, on the 3.3 V side.
- A reset/BOOTSEL button only if the module does not already have them.

## PCB layout requirements

- Two-layer board, 1.6 mm, 1 oz copper, standard JLCPCB or PCBWay rules (0.15 mm trace and space minimum, 0.3 mm drill minimum). Prefer 0.25 mm signal traces and 0.5 mm or wider for power.
- Bottom layer is a solid ground pour; top layer gets a ground pour too, stitched with vias. Keep the bottom plane as unbroken as possible.
- Place J1 and J2 on one edge, spaced and oriented like the existing breakout board so the flat cables reach without twisting; J3 and J4 next to them for stacking.
- Place U2, U3 and U4 between the connectors and the module, with bus traces as short and direct as possible. Signals run at about 1.25 MHz bus rate, so length matching is not needed, but keep ALE, WR\_N and the AD lines short and away from the wireless module.
- Keep copper and pours out from under the module's antenna, and put the antenna at a board edge with nothing metal nearby.
- The module's USB-C connector must be reachable from outside the board edge with the board installed.
- Four M3 mounting holes, one in each corner, connected to GND.
- Silkscreen: label every connector and pin 1, the net name next to each analyzer header pin, the board name "Wheelwriter Interface", a revision number and the date.
- Run DRC and ERC and fix every error before handing over.

## Open items: ask before guessing

I will supply or confirm these. If you cannot proceed without one, stop and ask rather than invent it.

1. **Waveshare RP2350B-Plus-W pinout**: which header pin carries each GPIO, the 5 V / VSYS input pin, the 3.3 V output pin and its current rating. Use the official Waveshare drawing and tell me which revision you used.
2. **Board outline**: maximum width and height to fit inside the typewriter where the option card sat. Until I send it, keep the board as small as practical and say what size you chose.
3. **Whether J1\_10, J1\_22, J2\_1, J2\_3 and J2\_5 should also go to spare GPIOs** through buffers. Default: pass-through only.
4. Anything in this prompt that seems inconsistent or electrically wrong: flag it in the design note rather than silently changing it.
