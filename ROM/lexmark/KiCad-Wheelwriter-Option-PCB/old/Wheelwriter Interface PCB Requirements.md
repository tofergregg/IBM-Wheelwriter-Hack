# Wheelwriter Interface PCB Requirements

Nov 17, 2026 · @Christopher Gregg

The board carries a Waveshare RP2350B-Plus-W, level translators and the option-connector headers; it needs 23 bus signals plus power, all of which fit the Pico's header GPIOs.

## Signals and direction

| Group | Lines | Direction (from the Pico) |
| --- | --- | --- |
| AD0-AD7 | 8 | Both ways: read every cycle, driven only when the typewriter reads from us |
| A8-A19 | 12 | In |
| ALE, IO/M, /WR | 3 | In |
| Ground and 5 V | as mapped | Power |
| JP1-10, JP1-22, JP2-1, JP2-3, JP2-5 | 5 | Not needed; pass through to a second connector pair to keep the board stackable like the original |

## Level translation

The bus is 5 V and the RP2350 runs at 3.3 V.

- **AD0-AD7: a dual-supply transceiver** such as the 74LVC8T245 (A side 3.3 V, B side 5 V). The Pico controls DIR and /OE.
  - Pull /OE high with a resistor so the transceiver cannot drive the bus while the Pico is unpowered, booting or crashed; otherwise a misbehaving Pico could stop the typewriter booting.
  - DIR normally points bus-to-Pico. The PIO switches it and enables the outputs only during cycles we answer: reads of our ROM window or of the status port `0x331`.
- **The 15 input lines:** two 74LVC245 (or 74LVC244) buffers powered from 3.3 V with outputs permanently enabled. LVC inputs tolerate 5 V. The RP2350's own 5 V tolerance may make these optional, but the buffers protect the Pico when it is unpowered and the typewriter is on.

Driving the data lines at 3.3 V directly is risky because the main board's receivers may need CMOS 5 V levels; the 8T245 removes that question.

## GPIO allocation

The PIO reads and writes groups of pins efficiently when they are consecutive GPIO numbers.

| GPIO | Signal |
| --- | --- |
| 0-7 | AD0-AD7 (through the 8T245) |
| 8-19 | A8-A19 |
| 20 | ALE |
| 21 | IO/M |
| 22 | /WR |
| 26, 27 | Transceiver DIR and /OE |
| 28 | Spare: bus clock (JP1-14) or JP1-10, for experiments |

That uses 25 of the 26 header GPIOs. Check the Waveshare board's header-to-GPIO numbering before routing: on a standard Pico the headers expose GPIO 0-22 and 26-28, with 23-25 and 29 used by the wireless module.

## Power

- **Supply:** take the typewriter's 5 V (JP1-7, 8, 9, 11; JP2-2, 6) into the Pico board's 5 V input through a Schottky diode or ideal-diode chip, so the typewriter supply and USB power cannot drive each other.
- **Translator rails:** the 8T245's 5 V side from the typewriter's 5 V; its 3.3 V side from the Pico's 3.3 V output.
- **Ground:** connect all eight ground pins (JP1-2, 4, 6, 15, 21; JP2-4, 11, 16), with a 0.1 uF bypass capacitor at each chip.

## Debug features and connectors

- **Analyzer header:** a 0.1-inch header carrying the bus signals, so the logic analyzer can watch the board in action, like the current breakout.
- **USB-C reachable from outside the case,** for flashing and as the host link.
- **Status LEDs** on spare pins (the Pico board already has user LEDs) for bring-up.
- **Connectors:** reuse the white 22-pin connectors from the breakout board; they mate with the flat cables from J11/J12 (or J13/J14).

Next on the firmware side: draft the PIO logic that matches this pinout (latching the address at ALE, deciding whether a cycle is ours, and when to enable and release the transceiver).
