WHEELWRITER INTERFACE - REV A
2026-11-17

Open Wheelwriter-Interface.kicad_pro in KiCad 8 or newer. Open the schematic
or PCB from the project manager. Keep this entire folder together: the local
symbol library, footprint folders, and library tables are part of the project.

Contents
  Wheelwriter-Interface.kicad_sch   Fully named schematic
  Wheelwriter-Interface.kicad_pcb   Routed two-layer PCB with filled ground pours
  BOM.csv                         Parts and removable-module headers
  GPIO-and-connector-map.csv       Exact pin/net assignments
  DESIGN-NOTES.txt                 Assumptions, changes, and unresolved fit items
  VALIDATION.txt                   Checks performed and their limits
  fabrication/                    Gerbers and metric Excellon drill files
  reports/                        ERC, DRC, and drill reports
  previews/                       Board and schematic views
  references/                     Reference drawings used for custom parts

The board outline is provisional: 116 x 65 mm with a lower-edge antenna notch.
Each FFC pair has 40 mm center spacing. Check the outline, mounting holes,
cable reach, and pin-1/contact orientation in the actual typewriter before
ordering. These dimensions were not measured from the photographs.

This is a hardware project. It does not include ROM-serving firmware.
GPIO40 is DIR: HIGH listens; LOW transmits. GPIO41 is OE_N: HIGH disables.
Keep outputs disabled until firmware has qualified a valid selected read.

The selected module is Waveshare RP2350B-Plus-W, NOT a standard Pico/Pico 2 W.
Do not substitute another module without checking every header connection.

Files use KiCad 8 syntax. ERC/DRC and plotting were run with installed KiCad
10.0.8; a KiCad 8 executable was not available. See VALIDATION.txt.
