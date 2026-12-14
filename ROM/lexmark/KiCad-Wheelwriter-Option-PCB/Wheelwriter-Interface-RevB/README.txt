WHEELWRITER INTERFACE - REV B - 2026-11-17

Open Wheelwriter-Interface.kicad_pro. Keep this whole folder together;
the symbols and footprints are bundled and use KiCad 8 file syntax.

Board: 65 x 116mm. One isolated, unplated 4mm mounting hole at (4,4)mm.
Install the PCB's top-left corner at (3.8,28.6)mm in the original card's
97 x 148mm frame. This aligns H1 with the measured (7.8,32.6)mm position.
See previews/Mechanical-fit.png and DESIGN-NOTES.txt before assembly.
Use a screw head/washer <=7mm OD. Check unused posts and cable clearance.

J1/J2 face right; J3/J4 face left. Longer cables are required as discussed.
The antenna has a left-edge notch; USB-C faces right. Male headers and
the Waveshare are already owned. Mouser-parts-list.txt lists the remaining
components for one board. BOM.csv contains the complete assembly inventory.

This revision keeps the electrical circuit and GPIO mapping from Rev A:
GPIO40=DIR (HIGH receive); GPIO41=OE_N (HIGH disabled); GPIO42=BUSCLK.
GPIO0-22 retain their contiguous mapping. No firmware is included.

Contents: editable schematic and routed PCB; local libraries; BOM and pin
map; design notes; fit/board/schematic previews; source drawings; ERC/DRC
reports; Gerbers and metric drill files. The fabrication ZIP contains only
manufacturing layers and drills for this revision.

Checks run with installed KiCad 10.0.8. An actual KiCad 8 executable was
not available; the files use KiCad 8 syntax and parser keywords.

Optional stencil: fabrication/Wheelwriter-Interface-F_Paste.gtp is now
included, along with a separate Wheelwriter-Interface-RevB-stencil.zip.
The board already defined paste apertures for every SMD pad; no circuit
or PCB geometry changed. See reports/Stencil-export-audit.txt.
