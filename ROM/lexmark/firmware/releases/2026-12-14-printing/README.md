# Demo release, 2026-12-14: printing over USB

The known-good build used for demos: text printing (`wwprint.py`, including
`--bidi`) and image printing (`wwraster.py`). No keystroke capture.

- `wheelwriter_interface.uf2` - ready to flash. Built with
  `-DWW_ROM_IMAGE=rpc -DWW_IRQ_PIN=26` (needs the JP1-8 MOSFET bodge on GPIO26).
- `module8088/rpc.asm`, `rpc.bin` - the rpc module (version 1) inside that build.
- `src/` - the RP2350 sources for that build.
- `tools/` - the host scripts.

To flash: hold BOOT, plug in USB (or press RESET while holding BOOT), then

    cp wheelwriter_interface.uf2 /Volumes/RP2350/

Then switch the typewriter on. Print with

    python3 tools/wwprint.py --bidi letter.txt
    python3 tools/wwraster.py picture.jpg --width 3

To rebuild this exact version from source, copy `src/` over
`firmware/rp2350/src/` and `module8088/rpc.bin` over `firmware/module8088/rpc.bin`.
