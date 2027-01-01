; rpc.asm - Wheelwriter option module: remote calls from the RP2350.
;
; The boot ROM far-calls offset 6 at power-on. We install an INT 7Dh handler
; (typewriter interrupt line 5, which the board raises by pulling JP1-8 low),
; unmask line 5, and return. Each time the board raises the line, the
; handler reads a request from the window, makes the requested software
; interrupt with the requested registers, and writes the returned registers
; back into the window, where the board captures them.
;
; Build:  nasm -f bin -o rpc.raw rpc.asm
;         python3 wwmod.py rpc.raw rpc.bin
;
; Request (read by us; the RP2350 pokes it into the image it serves):
;   8000:7E00  seq    request number, echoed back last
;   8000:7E01  int    interrupt number
;   8000:7E02  AX, BX, CX, DX, SI, DI, ES, DS   (words, in that order)
; Reply (written by us; captured by the RP2350):
;   8000:7E40  AX, BX, CX, DX, SI, DI, ES, FLAGS   (words)
;   8000:7E50  seq    written last: the reply is complete
;
; Keystrokes: we also hook INT 4Ah, the typewriter's keyboard service
; (4000:009E). Its AH=00 call takes the next key from the keyboard buffer;
; with none waiting it returns AX=2000h. Every call is passed to the original
; handler, which we keep in the spare vector F8h. When AH=00 returns a key, we
; write the returned registers into the window, where the board captures them:
;   8000:7E60  AX, BX   (words; the write to 7E63 = BH comes last)
; When the board sets bit 0 of 8000:7E70 in the image it serves (half-duplex
; mode), the key is reported but the caller is told there was none
; (AX=2000h), so the typewriter does not act on it. Keys listed in the hotkey
; table at 8000:7E71 (four AL, key-code byte pairs, key code without the
; release bit; FFh never matches) are always swallowed that way: the board
; uses them for its own commands (Code+3, Code+2: USB keyboard mode). When
; bit 1 of 8000:7E70 is set (USB keyboard mode), every Code combination
; (AL=1Bh) is swallowed, so Code belongs to the computer.
; AL is the key's character code, BH the raw key code (bit 7 = release).
; The typewriter's own handling of the key is unchanged.
;
; Handshake with the board's printer-port emulation (ww_lpt.c), the same as
; the IBM module's: 17h to port 331h when we have taken the interrupt (the
; board releases JP1-8), 67h when we are ready for the next one.
;
; Interrupt controller usage copied from the IBM printer module:
;   port EAh bit 5 = mask for line 5 (1 = masked), 7Ch to port EBh = EOI.
;
; Only 8086 instructions: the Wheelwriter has an 8088.

        cpu     8086
        bits    16
        org     0

MODULE_ID   equ 0EDh
LEN_PARAS   equ 80h             ; 2 KB
WIN_SEG     equ 8000h
VEC_7D      equ 7Dh * 4
VEC_4A      equ 4Ah * 4
VEC_KBD_OLD equ 0F8h * 4        ; spare vector: the original INT 4Ah
MB_KEY      equ 7E60h
MB_CTRL     equ 7E70h           ; poked by the board: bit 0 = swallow keys, bit 1 = swallow Code combos
MB_HOTKEYS  equ 7E71h           ; poked by the board: 4 x (AL, key code)
MB_REQ         equ 7E00h
MB_REP         equ 7E40h
PORT_CTRL   equ 331h

header:
        db      55h, 0AAh
        db      MODULE_ID
        db      00h             ; flags: bit 7 clear = call our entry point
        dw      LEN_PARAS
        jmp     near entry      ; offset 6
        db      0, 0, 0, 0
        db      'WW rpc module 5', 0

        times   0C0h - ($ - $$) db 0
params:
        db      'WWRP'          ; magic, recognised by ww_module.c

; ---------------------------------------------------------------------------
; Boot entry (far call, AL = boot mode).
; ---------------------------------------------------------------------------
entry:
        push    ax
        push    dx
        push    ds
        xor     ax, ax
        mov     ds, ax
        cli
        mov     word [VEC_7D], isr
        mov     word [VEC_7D + 2], WIN_SEG
        mov     ax, [VEC_4A]    ; keep the keyboard service in vector F8h
        mov     [VEC_KBD_OLD], ax
        mov     ax, [VEC_4A + 2]
        mov     [VEC_KBD_OLD + 2], ax
        mov     word [VEC_4A], kbd
        mov     word [VEC_4A + 2], WIN_SEG
        in      al, 0EAh
        and     al, 0DFh        ; unmask line 5
        out     0EAh, al
        sti
        mov     al, 67h         ; tell the board we are ready
        mov     dx, PORT_CTRL
        out     dx, al
        pop     ds
        pop     dx
        pop     ax
        retf

; ---------------------------------------------------------------------------
; INT 4Ah hook: report each key read with AH=00, then return what the
; original handler returned, flags included (RETF 2 drops the caller's flags).
; ---------------------------------------------------------------------------
kbd:
        test    ah, ah
        jnz     .pass
        int     0F8h
        pushf
        ; A key came back if AL (its character) is nonzero, as the typewriter's
        ; own loop (F000:012E) tests, or if AH bit 5 is clear. AH bit 5 alone
        ; is not "no key": it is set whenever the buffer is now empty,
        ; including after returning the last key. No key at all is AX=2000h.
        test    al, al
        jnz     .report
        test    ah, 20h
        jnz     .done
.report:
        push    ds
        push    si
        push    cx
        push    dx
        push    ax
        mov     ax, WIN_SEG
        mov     ds, ax
        pop     ax
        mov     [MB_KEY], ax
        mov     [MB_KEY + 2], bx ; BH (7E63) last: the board reports on it
        mov     dl, 1           ; DL = 1: swallow the key
        test    byte [MB_CTRL], 1 ; half duplex? (set by the board)
        jnz     .decided
        cmp     al, 1Bh         ; a Code combination...
        jne     .table
        test    byte [MB_CTRL], 2 ; ...in USB keyboard mode?
        jnz     .decided
.table:
        mov     dh, bh
        and     dh, 7Fh         ; key code without the release bit
        mov     si, MB_HOTKEYS
        mov     cx, 4
.hotkey:
        cmp     al, [si]
        jne     .next
        cmp     dh, [si + 1]
        je      .decided        ; one of the board's hotkeys
.next:
        add     si, 2
        loop    .hotkey
        mov     dl, 0           ; an ordinary key: pass it on
.decided:
        test    dl, dl
        pop     dx              ; (POP leaves the flags alone)
        pop     cx
        pop     si
        pop     ds
        jz      .done
        mov     ax, 2000h       ; tell the caller there was no key
.done:
        popf
        retf    2
.pass:
        int     0F8h
        retf    2

; ---------------------------------------------------------------------------
; INT 7Dh: one remote call.
; ---------------------------------------------------------------------------
isr:
        push    ax
        push    bx
        push    cx
        push    dx
        push    si
        push    di
        push    bp
        push    ds
        push    es

        in      al, 0EAh
        or      al, 20h         ; mask line 5 while we work
        out     0EAh, al
        mov     al, 17h         ; taken: the board releases JP1-8
        mov     dx, PORT_CTRL
        out     dx, al
        ; Give the board time to release JP1-8 before the end-of-interrupt.
        ; The line is level-sensitive: an EOI while it is still low leaves a
        ; request pending, and unmasking at the end then runs the request a
        ; second time. (The IBM module also acknowledges the card first.)
        mov     cx, 20
.settle:
        loop    .settle
        mov     al, 7Ch         ; end of interrupt
        out     0EBh, al
        sti

        mov     ax, WIN_SEG
        mov     es, ax
        xor     bx, bx
        mov     ds, bx
        mov     bl, [es:MB_REQ + 1]
        shl     bx, 1
        shl     bx, 1           ; DS:BX -> vector

        ; Build an INT-style frame, then jump to the vector with RETF.
        pushf
        push    cs
        mov     ax, .back
        push    ax
        push    word [bx + 2]   ; vector segment
        push    word [bx]       ; vector offset

        mov     ax, [es:MB_REQ + 2]
        mov     bx, [es:MB_REQ + 4]
        mov     cx, [es:MB_REQ + 6]
        mov     dx, [es:MB_REQ + 8]
        mov     si, [es:MB_REQ + 0Ah]
        mov     di, [es:MB_REQ + 0Ch]
        push    word [es:MB_REQ + 0Eh]
        push    word [es:MB_REQ + 10h]
        pop     ds
        pop     es
        retf                    ; into the handler; its IRET comes back here

.back:
        pushf
        push    es
        push    ds
        push    ax
        mov     ax, WIN_SEG
        mov     ds, ax
        pop     ax
        mov     [MB_REP + 0], ax
        mov     [MB_REP + 2], bx
        mov     [MB_REP + 4], cx
        mov     [MB_REP + 6], dx
        mov     [MB_REP + 8], si
        mov     [MB_REP + 0Ah], di
        pop     ax              ; returned DS (not reported)
        pop     ax              ; returned ES
        mov     [MB_REP + 0Ch], ax
        pop     ax              ; returned flags
        mov     [MB_REP + 0Eh], ax
        mov     al, [MB_REQ + 0]
        mov     [MB_REP + 10h], al ; last: the reply is complete

        cli
        in      al, 0EAh
        and     al, 0DFh        ; unmask line 5
        out     0EAh, al
        mov     al, 67h         ; ready for the next request
        mov     dx, PORT_CTRL
        out     dx, al

        pop     es
        pop     ds
        pop     bp
        pop     di
        pop     si
        pop     dx
        pop     cx
        pop     bx
        pop     ax
        iret
