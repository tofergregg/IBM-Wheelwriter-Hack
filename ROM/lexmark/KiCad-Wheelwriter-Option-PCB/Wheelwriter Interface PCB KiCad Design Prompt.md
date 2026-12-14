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

## Rev C: what changes from Rev B

If you are given the Rev B KiCad project, start from it and keep everything not listed here. Rev C makes three changes:

1. **DIR, OE\_N and BUSCLK move from GPIO40/41/42 to GPIO26/27/28.** On the RP2350B a PIO block sees only 32 consecutive GPIOs (GPIO0 to 31 or GPIO16 to 47). The PIO program that drives AD0 to AD7 on GPIO0 to 7 must also switch the transceiver, so DIR and OE\_N must be inside GPIO0 to 31. GPIO26 to 28 are on the module's underside pads, so the board now connects to those pads (see Circuit).
2. **The six spare bus lines (ALE2, J1\_10, J1\_22, J2\_1, J2\_3, J2\_5) get buffered inputs**, and five of them also get an open-drain driver. See "Spare bus lines" under Circuit.
3. **The address and control inputs stay input-only.** This is deliberate: the bus has no HOLD/HLDA, so the card can never master it, and making these lines bidirectional would only allow a firmware bug to fight the main board's drivers. Do not add direction control to U3 or U4.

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
| 5 | ALE2 (copy of ALE; spare input only) |  | 6 | GND |
| 7 | +5V\_BUS |  | 8 | +5V\_BUS |
| 9 | +5V\_BUS |  | 10 | J1\_10 (pull-up on main board; spare input + open-drain drive) |
| 11 | +5V\_BUS |  | 12 | IO\_M |
| 13 | WR\_N |  | 14 | BUSCLK (1.25 MHz; optional spare GPIO) |
| 15 | GND |  | 16 | A19 |
| 17 | A18 |  | 18 | A17 |
| 19 | A16 |  | 20 | A15 |
| 21 | GND |  | 22 | J1\_22 (spare input + open-drain drive) |

**J2**

| Pin | Net |  | Pin | Net |
| --- | --- | --- | --- | --- |
| 1 | J2\_1 (spare input + open-drain drive) |  | 2 | +5V\_BUS |
| 3 | J2\_3 (spare input + open-drain drive) |  | 4 | GND |
| 5 | J2\_5 (spare input + open-drain drive) |  | 6 | +5V\_BUS |
| 7 | AD0 |  | 8 | AD1 |
| 9 | AD2 |  | 10 | AD3 |
| 11 | GND |  | 12 | AD4 |
| 13 | AD5 |  | 14 | AD6 |
| 15 | AD7 |  | 16 | GND |
| 17 | A8 |  | 18 | A9 |
| 19 | A10 |  | 20 | A11 |
| 21 | A12 |  | 22 | A13 |

J1/J3 and J2/J4 are wired pin-for-pin. The six spare nets (ALE2, J1\_10, J1\_22, J2\_1, J2\_3, J2\_5) also branch to the spare-line circuit described under Circuit. ALE2 is its own net; do not short it to ALE.

## Circuit

**Microcontroller.** U1 is a Waveshare RP2350B-Plus-W module (RP2350B plus a CYW43439 wireless chip, USB-C, BOOT and RESET buttons, LED on GPIO23). The RP2350 runs at 3.3 V and its pins are not 5 V tolerant, so every bus signal passes through a buffer.

Rev C uses some of the module's **underside pads** as well as its two edge headers (GPIO24 to 35 and GPIO43 to 45 are on underside pads). Take the underside pad positions from the official Waveshare drawing. Mount the module so it stays removable if practical (sockets or pin rows under those pads as well as the two 1x20 sockets); if that is not practical, design it to be soldered down and say so. **Reserved GPIOs, do not use:** GPIO23 (on-board LED) and GPIO36 to 39 (wireless chip: WL\_ON, WL\_D, WL\_CS, WL\_CLK). Confirm every pad you use against the Waveshare schematic.

**Data bus (bidirectional).** U2 is an SN74LVC4245APWR (TSSOP-24) between AD0 to AD7 and GPIO0 to GPIO7, as in Rev B. It was chosen over the 74LVC8T245 because its 5 V side accepts TTL input levels (2 V minimum high).

- A port on +5V\_BUS (to the AD nets), B port on 3.3 V (to GPIO0 to GPIO7).
- DIR to **GPIO26** with a 10 kΩ pull-up to 3.3 V. HIGH = A to B (bus to Pico, listen), so at reset the board only listens.
- OE\_N to **GPIO27** with a 10 kΩ pull-up to 3.3 V, so at reset the transceiver is disabled and the board never drives the bus before the firmware is ready.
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

The data and address bits must stay on consecutive GPIOs as shown (GPIO0 to GPIO22), because the PIO program samples them as one contiguous block. DIR, OE\_N and BUSCLK must be on GPIO26, 27 and 28 (inside the same 32-GPIO PIO window). Do not reorder any of these to simplify routing; reorder buffer channels instead if needed, and tell me what you changed.

**Spare bus lines.** U5 is a third SN74LVC245APW at 3.3 V, wired like U3 and U4 (DIR fixed bus to Pico, OE\_N to GND), that lets the firmware watch the six spare lines. Five of those lines also get an open-drain driver so a future feature can pull them low (for example if one turns out to be a READY or interrupt line). Do not use auto-direction level shifters (TXB0108, TXS0108 or BSS138 breakout-style circuits): they misbehave with the main board's pull-up on J1\_10, add their own pull-ups to unknown lines, and can flip direction on noise.

| Net | U5 channel | Sense GPIO | 100 kΩ pull-down at U5 input | Open-drain driver | Drive GPIO |
| --- | --- | --- | --- | --- | --- |
| J1\_10 | 0 | GPIO29 | No (main board has a pull-up) | Q1 | GPIO30 |
| ALE2 | 1 | GPIO31 | No (driven by main board) | None (never drive) | none |
| J1\_22 | 2 | GPIO32 | Yes | Q2 | GPIO24 |
| J2\_1 | 3 | GPIO33 | Yes | Q3 | GPIO25 |
| J2\_3 | 4 | GPIO34 | Yes | Q4 | GPIO43 |
| J2\_5 | 5 | GPIO35 | Yes | Q5 | GPIO44 |

J1\_10's sense and drive pins are inside the GPIO0 to 31 PIO window on purpose, in case it turns out to be a timing-critical line such as READY. Tie U5's unused inputs (channels 6 and 7) to GND.

Each open-drain driver: a logic-level N-channel MOSFET that is fully on at 2.5 V gate drive (for example BSS138, SOT-23). Source to GND; drain to the bus net through a 100 Ω series resistor; gate to its drive GPIO, with a 100 kΩ pull-down from gate to GND so it is off at reset. The driver can only pull the line low, never drive it high.

**Power.** As in Rev B: +5V\_BUS feeds the module's VSYS (header pin 39) through an SS14 Schottky diode (anode +5V\_BUS, cathode VSYS) so USB power cannot back-feed the typewriter. Module VBUS (pin 40) stays unconnected. The module's 3V3 output (pin 36) powers the B side of U2 and U3, U4 and U5. If you think the module's regulator cannot supply this comfortably, say so rather than adding a regulator silently.

**Decoupling.** 100 nF ceramic on every supply pin of U2 (three pins), U3, U4 and U5, placed right at the pin; one 10 µF bulk capacitor on +5V\_BUS near the connectors and one on 3.3 V.

**Extras.**

- Use the module's own LED (GPIO23) and BOOT/RESET buttons; do not add more.
- J5: a 2x13 0.1 inch logic-analyzer header on the 3.3 V side. Pins 1 to 23 = GPIO0 to GPIO22 in order, pin 24 = GPIO28 (BUSCLK), pins 25 and 26 = GND.
- J6: a 2x5 0.1 inch header for the spare lines on the 3.3 V side: GPIO26 (DIR), GPIO27 (OE\_N), GPIO29, GPIO31 to GPIO35, and two GND pins. Label each pin with its net name.

## PCB layout requirements

- Two-layer board, 1.6 mm, 1 oz copper, standard JLCPCB or PCBWay rules (0.15 mm trace and space minimum, 0.3 mm drill minimum). Prefer 0.25 mm signal traces and 0.5 mm or wider for power.
- Bottom layer is a solid ground pour; top layer gets a ground pour too, stitched with vias. Keep the bottom plane as unbroken as possible.
- Place J1 and J2 on one edge, spaced and oriented like the existing breakout board so the flat cables reach without twisting; J3 and J4 next to them for stacking.
- Place U2, U3, U4 and U5 between the connectors and the module, with bus traces as short and direct as possible. Put Q1 to Q5 and their resistors close to the connectors. Signals run at about 1.25 MHz bus rate, so length matching is not needed, but keep ALE, WR\_N and the AD lines short and away from the wireless module.
- Keep copper and pours out from under the module's antenna, and put the antenna at a board edge with nothing metal nearby.
- The module's USB-C connector must be reachable from outside the board edge with the board installed.
- Keep Rev B's mechanical design: 65 x 116 mm outline (grow it only if the extra parts need room, and say by how much), one 4 mm unplated mounting hole H1 at (4, 4) mm from the upper-left corner with an 8.5 mm copper keep-out, the antenna notch on the left edge, and the connector orientation and spacing from Rev B.
- Silkscreen: label every connector and pin 1, the net name next to each analyzer header pin, the board name "Wheelwriter Interface", a revision number and the date.
- Run DRC and ERC and fix every error before handing over.

## Open items: ask before guessing

I will supply or confirm these. If you cannot proceed without one, stop and ask rather than invent it.

1. **Underside pad geometry and removability**: confirm the positions of the Waveshare underside pads for GPIO24 to 35 and GPIO43 to 44 from the official drawing, and tell me whether the module can still be socketed.
2. **Board size**: if U5, Q1 to Q5 and J6 do not fit in 65 x 116 mm, tell me the size you need before changing the outline.
3. Anything in this prompt that seems inconsistent or electrically wrong: flag it in the design note rather than silently changing it.

*Resolved:* with the typewriter powered on, every pin on both headers measures 5.08 V or less, so all six spare lines are safe for U5's 5 V-tolerant inputs (5.5 V maximum).
