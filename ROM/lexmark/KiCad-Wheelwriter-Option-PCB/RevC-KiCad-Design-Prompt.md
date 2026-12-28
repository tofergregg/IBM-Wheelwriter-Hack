# Wheelwriter Interface Rev C: KiCad Design Prompt

2026-12-14. Supersedes `Wheelwriter Interface PCB KiCad Design Prompt.md` (Nov 17), whose "Rev C" section was written before Rev B was built and tested. Where the two disagree, this document wins.

*Paste everything below into the LLM that produced Rev B, together with the Rev B KiCad project.*

---

You are an experienced PCB designer. You designed Rev B of this board. Rev B has now been built, debugged and run in a Wheelwriter 30 Series II typewriter: it serves a ROM image to the typewriter's 8088, prints text and images, and captures keystrokes. Rev C fixes what bring-up found, makes the board fit the typewriter properly, and adds troubleshooting access. **Start from the Rev B KiCad project and keep everything not listed here.**

## Deliverables

1. Updated schematic and PCB (KiCad 8), every net named as in this document, passing ERC and DRC with no errors.
2. BOM (CSV) with manufacturer part numbers.
3. Gerbers, drill files and a paste stencil for JLCPCB or PCBWay.
4. A GPIO and connector map (CSV), as for Rev B.
5. A design note listing every assumption, every deviation from this document and every open item you could not resolve. **Do not guess silently: ask, or mark it clearly as an assumption.**

## What Rev B taught us (background for the changes)

- **J1 pins 7, 8, 9 and 11 are not a 5 V supply.** They are signal lines that the typewriter pulls up to 5 V. Rev B tied them to `+5V_BUS`, and the typewriter would not boot until that trace was cut. J1-8 turned out to be the typewriter's **interrupt request line 5**: active low, open collector, which the IBM card drives with a 7407. J1-11 goes to a preset input on the IBM card, so it is probably a typewriter reset. J1-7 and J1-9 are unused by the IBM card.
- **Interrupt bodge on Rev B (working):** a 2N7000 with its drain on J1-8, source to GND, gate to the module's underside GPIO26 pad through 150 Ω, and about 100 kΩ from gate to GND. Rev C builds this in.
- **TSSOP joints failed.** Three separate open joints on U2 (0.65 mm pitch) each caused a failure that took hours to find.
- **The transceiver control lines were the hardest signals to probe** (DIR and OE_N on U2), and the analyzer header had too few grounds: a probe ground landed on a signal pin.
- **ALE ringing:** serving reads was unreliable unless a logic-analyzer probe was clipped onto ALE. The firmware now ignores ALE for about 430 ns after each fall, but the board should not depend on that.
- **Fit and cables:** the connectors must face the short edge (see below), and Rev B needs cables with contacts on opposite sides. Rev C must use ordinary same-side cables like the IBM card's.

## Changes for Rev C

### 1. Connector position and cable type

- **Position:** put J1 and J2 so their cable openings face the **short edge farthest from the mounting hole** (the bottom edge in the Rev B drawing orientation). That edge is next to the typewriter's own connectors when installed. Keep Molex 39-53-2224 (22 circuits, 1.25 mm pitch, right angle, top contact, slider actuator).
- **Left and right:** viewed from the top, **J1 (JP1) on the right and J2 (JP2) on the left**, as on Rev B, so the typewriter's cables reach their connectors without crossing. Arrange J3/J4 to match. (Added after the first Rev C layout placed them the other way round.)
- **Width:** each housing is 33.25 mm wide, so two side by side need 66.5 mm plus clearance, which is more than Rev B's 65 mm. The board may grow within the original card's 97 x 148 mm envelope (Rev B's placement within that envelope is in its design notes). Report the size you choose, and recheck the mounting hole, antenna clearance and USB-C access.
- **Cables (important):** Rev C must work with **same-side cables** (contacts on the same side at both ends, "Type A"), like the IBM card's. With the same connector mounted on the same side of the board, switching from opposite-side to same-side cables **reverses the pin order** at our end. So:
  - In the tables below, the pin numbers are the **typewriter's** connector pins (JP1-n, JP2-n), which are the same as Rev B's J1/J2 pin numbers.
  - Unless the mechanical arrangement you choose changes this, the J1 contact that the connector datasheet numbers **c** must carry JP1 signal **23 − c** (and the same for J2, J3 and J4). Contact 1 carries JP1-22, contact 22 carries JP1-1.
  - Work this out explicitly from the connector drawing and the cable's path into the typewriter, and **show the reasoning** in the design note: which side the cable contacts face, where the cable bends, and where pin 1 ends up at each end. If a bottom-contact version of the same Molex series would give the correct order without renumbering, you may propose that instead.
  - Silkscreen at each connector: "JP1" or "JP2", a **typewriter pin 1** marker, and "SAME-SIDE CABLE".
- **J3 and J4** (stacking pass-through) stay, wired signal-for-signal in parallel with J1 and J2. Place them wherever they fit; the same pin-order rule applies to them.

### 2. Pin assignment (by typewriter pin)

**JP1 (J1, J3):**

| Pin | Net | | Pin | Net |
|---|---|---|---|---|
| 1 | A14 | | 2 | GND |
| 3 | ALE | | 4 | GND |
| 5 | ALE2 (copy of ALE) | | 6 | GND |
| 7 | **JP1_7** (pulled up on typewriter, unknown) | | 8 | **IRQ5_N** (interrupt request, active low) |
| 9 | **JP1_9** (pulled up, unknown) | | 10 | JP1_10 (pulled up, unknown) |
| 11 | **RESET_N?** (typewriter-driven, probably reset) | | 12 | IO_M |
| 13 | WR_N | | 14 | BUSCLK |
| 15 | GND | | 16 | A19 |
| 17 | A18 | | 18 | A17 |
| 19 | A16 | | 20 | A15 |
| 21 | GND | | 22 | JP1_22 (unknown) |

**JP2 (J2, J4):**

| Pin | Net | | Pin | Net |
|---|---|---|---|---|
| 1 | JP2_1 (unknown) | | 2 | +5V_BUS |
| 3 | JP2_3 (unknown) | | 4 | GND |
| 5 | JP2_5 (unknown) | | 6 | +5V_BUS |
| 7 | AD0 | | 8 | AD1 |
| 9 | AD2 | | 10 | AD3 |
| 11 | GND | | 12 | AD4 |
| 13 | AD5 | | 14 | AD6 |
| 15 | AD7 | | 16 | GND |
| 17 | A8 | | 18 | A9 |
| 19 | A10 | | 20 | A11 |
| 21 | A12 | | 22 | A13 |

- **Power comes only from JP2-2 and JP2-6** (`+5V_BUS`), as on the IBM card. JP2-4 is GND (Rev B grounds it and the typewriter runs normally).
- **The ten spare lines** (ALE2, JP1_7, IRQ5_N, JP1_9, JP1_10, RESET_N, JP1_22, JP2_1, JP2_3, JP2_5) each get their own net. **None of them connects to any rail, to each other, or to any circuit on the board except through the jumper block (change 3).** Each one passes through to J3/J4 and to the jumper block, and nothing else.

### 3. Spare-line jumper block (new)

Every spare line is disconnected by default and can be connected to a sense input or an open-drain driver with a shunt or a jumper wire.

**J6: 2x10, 2.54 mm, male.** One row carries the ten spare lines; the opposite row carries a board function, so a shunt across a column connects that line to that function. Jumper wires can connect any line to any function.

| Column | Bus row | Function row | Default |
|---|---|---|---|
| 1 | ALE2 | S8 (sense) | open |
| 2 | JP1_7 | S2 (sense) | open |
| 3 | IRQ5_N | D1 (driver) | **shunt fitted**: our interrupt to the typewriter |
| 4 | JP1_9 | S3 (sense) | open |
| 5 | JP1_10 | D2 (driver) | open |
| 6 | RESET_N | S1 (sense) | open |
| 7 | JP1_22 | S4 (sense) | open |
| 8 | JP2_1 | D3 (driver) | open |
| 9 | JP2_3 | S5 (sense) | open |
| 10 | JP2_5 | S6 (sense) | open |

Silkscreen the line name and the function name at every pin.

**Drivers D1–D3:** logic-level N-channel MOSFET fully on at 2.5 V gate drive (BSS138 or similar, SOT-23; a 2N7000 works on Rev B). Source to GND. Drain to the J6 function pin through 100 Ω. Gate from its GPIO through 150 Ω, with 100 kΩ from gate to GND so the driver is off at reset and while the module is unplugged. They can only pull a line low.

**Sense S1–S8:** U5, a 74LVC245 at 3.3 V (SOIC-20; 5 V-tolerant inputs), wired like U3/U4 (DIR fixed bus to Pico, OE_N to GND). Each input has a 100 kΩ pull-down, so an unjumpered input reads 0. U5's inputs are 5.5 V tolerant, and every spare line measures 5.08 V or less with the typewriter on.

- **S7 is not on J6:** it is **typewriter power sense**, `+5V_BUS` through a 10 kΩ series resistor into U5 channel 7, so the firmware sees the typewriter switch off directly (see change 8).

**GPIO assignment:**

| Function | GPIO | Note |
|---|---|---|
| D1 | **GPIO26** | The firmware already uses GPIO26 for the interrupt |
| D2 | GPIO27 | |
| D3 | GPIO28 | |
| S1 | GPIO29 | |
| S2 | GPIO30 | |
| S3 | GPIO31 | S1–S3 are inside the GPIO0–31 PIO window in case a line turns out to be timing-critical |
| S4 | GPIO32 | |
| S5 | GPIO33 | |
| S6 | GPIO34 | |
| S7 | GPIO35 | Typewriter power sense |
| S8 | GPIO43 | |

All of these are on the Waveshare RP2350B-Plus-W's **underside pads**. Confirm every pad against the official Waveshare drawing and schematic.

**How the underside pads connect is an open item for the user to decide.** On Rev B the module is socketed and the underside pads are unused. The user's interrupt bodge is a wire soldered to the GPIO26 underside pad. Options:
- (a) Keep the module socketed, and give the carrier a row of labeled solder pads or a 1x12 0.1 inch header next to the module for short wires from the underside pads. This is the user's current method.
- (b) Pogo pins or a second socket under the underside pads, if the geometry allows.
- (c) Solder the module down.

Recommend one, with reasons, and state the module's height above the carrier for each.

### 4. GPIOs that do not change

The firmware is tested on Rev B's assignment, so keep it exactly:

| Net | GPIO | Via |
|---|---|---|
| AD0–AD7 | GPIO0–7 | U2 (SN74LVC4245A) |
| A8–A15 | GPIO8–15 | U3 |
| A16–A19 | GPIO16–19 | U4 |
| ALE, IO_M, WR_N | GPIO20, 21, 22 | U4 |
| BUSCLK | GPIO42 | U4 |
| U2 DIR | GPIO40 | 10 kΩ pull-up to 3.3 V (listen at reset) |
| U2 OE_N | GPIO41 | 10 kΩ pull-up to 3.3 V (disabled at reset) |

The old prompt's plan to move DIR, OE_N and BUSCLK to GPIO26–28 is **cancelled**. The firmware runs the transceiver control from a second PIO block, so GPIO40/41 work as they are. Reserved, do not use: GPIO23 (module LED) and GPIO36–39 (wireless chip).

### 5. Hand-assembly packages

- U2: SN74LVC4245A**DW** (SOIC-24) in place of the PW (TSSOP-24).
- U3, U4, U5: SN74LVC245A**DW** (SOIC-20).
- Passives: **1206** wherever practical, keeping values, voltage ratings and dielectrics; decoupling right at the supply pins. List any exception.
- Confirm the DW pinouts against the TI datasheets.

### 6. Test and analyzer access

- **J5 analyzer header: 2x17, 2.54 mm.** It carries 26 signals: GPIO0–22, GPIO40 (DIR), GPIO41 (OE_N) and GPIO42 (BUSCLK). It also carries **8 GND pins**, at least one for every four signals and spread along the header. Silkscreen the net name at every pin. GPIO40 must be on this header so the analyzer can trigger on it.
- **Two ground posts** (a wire loop or a 1-pin post) for analyzer and oscilloscope clip leads, one near J5 and one near the connectors.
- **Labeled test points** on U2's DIR and OE_N pins, and on the 5 V side of ALE, WR_N and IO_M (for an oscilloscope).

### 7. Signal integrity on the strobes

- Add a series resistor footprint between the connector and the buffer input on **ALE, WR_N and IO_M**: 1206, fitted with 0 Ω, to be changed to 33–100 Ω if needed.
- Add a capacitor-to-GND footprint on **ALE** at the buffer input (22–47 pF, **not fitted** by default).
- Keep the bus traces short, and keep ALE and WR_N away from the wireless module and from each other.
- Do not add Schmitt-trigger buffers unless the board area allows a DNP footprint option. If it does, put a 74LVC1G17 footprint in ALE's path with 0 Ω bypass links.
- **Pull-downs on the strobes:** a 100 kΩ resistor from **ALE, IO_M, WR_N and BUSCLK** to GND, at the buffer input (bus side). While the typewriter is off its bus lines float. Noise on ALE then made the firmware's bus state machines miscount cycles and answer every read wrong once the typewriter came on, unless a logic-analyzer probe happened to be holding the line. (The firmware now restarts the state machines when the bus starts, but the board should not need that.) 100 kΩ is negligible load for the typewriter's TTL drivers.

### 8. Power

- As Rev B: `+5V_BUS` to the module's VSYS (header pin 39) through an SS14 Schottky. Module VBUS (pin 40) unconnected. The module's 3V3 output (pin 36) powers the B side of U2 and U3–U5.
- **USB dropouts (diagnosed 2026-12-14):** switching the typewriter **on or off** disrupts the USB link for several seconds, while the RP2350 keeps running. The Mac is on battery, so this is not a mains ground loop. The likely cause is the typewriter's ground jumping relative to the Mac at power transitions, with the only return path through the USB cable. It goes away when a second ground connection exists between the board and the Mac (a logic analyzer plugged into the same Mac). The planned fix is an **external USB isolator** (ADuM3160/4160 class, full speed) between the host and the board: the USB-C connector is on the Waveshare module, so the carrier cannot isolate USB itself. On the carrier:
  - a **TVS diode footprint on `+5V_BUS`** near the connectors (for example SMAJ5.0A);
  - a **chassis ground option:** make H1 a plated hole with its pad connected to GND through a 0 Ω link (1206, **not fitted** by default), so the board's ground can be tied to the typewriter's metal frame if that proves to help. Rev B's H1 is unplated and isolated, and the original card's mounting pad function is unknown, so keep it isolated unless the link is fitted;
  - a **GND test loop** near the module's USB-C connector, for an extra ground lead to the host during testing.
- Do not redesign the power path without asking.

### 9. Silkscreen and documentation

"Wheelwriter Interface Rev C", the date, every connector name, the typewriter pin 1 markers and "SAME-SIDE CABLE" at J1–J4, J6 line and function names, and J5 net names.

## Open items: ask before guessing

1. How the underside pads connect (change 3, options a–c).
2. Board size, if the connectors on the short edge force it beyond 65 x 116 mm (change 1).
3. The pin-order reasoning for same-side cables (change 1). The user will verify it with a continuity test on the real cables before ordering, so make it easy to check: give the contact-to-signal table for J1 and J2.
4. Anything here that seems electrically wrong or inconsistent: flag it in the design note rather than silently changing it.
