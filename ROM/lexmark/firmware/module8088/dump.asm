; dump.asm - Wheelwriter option module that copies memory out over the bus.
;
; The typewriter's boot ROM scans for option modules on 4 KB boundaries,
; checks each one's header and checksum, and far-calls offset 6 of every
; module whose flags byte has bit 7 clear. This module, served by the RP2350
; in the window at 8000:0000, uses that call to read memory regions and write
; every byte to a mailbox address inside the window. The RP2350 captures those
; writes and streams them to the host over USB.
;
; Build:  nasm -f bin -o dump.raw dump.asm
;         python3 wwmod.py dump.raw dump.bin     (pads, adds trailer, checksum)
;
; Mailbox (all inside our window, segment 8000h):
;   8000:7F00  CMD   command byte, followed by its argument bytes on ARG
;   8000:7F01  ARG   argument bytes
;   8000:7F02  DATA  data bytes
;   8000:7F10  FLOW  read by us: 00 = wait (the RP2350 is behind), else go
;
; Commands:
;   'B' al          begin; al = the value the boot ROM passed in AL
;   'R' s0 s1 p0 p1 region start: segment and paragraph count, little-endian
;   (DATA bytes)    p * 16 data bytes
;   'E' sum         region end; sum = 8-bit sum of the region's bytes
;   'T'             flow control timed out; we stopped waiting for FLOW
;   'Z'             all regions done
;
; Only 8086 instructions: the Wheelwriter has an 8088.

        cpu     8086
        bits    16
        org     0

MODULE_ID   equ 0EEh        ; unused by IBM as far as we know
LEN_PARAS   equ 80h         ; module length: 128 paragraphs = 2 KB
MAX_REGIONS equ 12

WIN_SEG     equ 8000h
MB_CMD      equ 7F00h
MB_ARG      equ 7F01h
MB_DATA     equ 7F02h
MB_FLOW     equ 7F10h

; ---------------------------------------------------------------------------
; Header (same layout as IBM's modules). The checksum covers the bytes at
; offsets 1, 2, 4 and 8, and the first byte of paragraphs 1, 2, 4, 8, ...
; wwmod.py stores it at offset 0Eh of the last paragraph.
; ---------------------------------------------------------------------------
header:
        db      55h, 0AAh       ; signature
        db      MODULE_ID
        db      00h             ; flags: bit 7 clear = call our entry point
        dw      LEN_PARAS
        jmp     near entry      ; offset 6: entry point (far-called)
        db      0, 0, 0, 0
        db      'WW dump module 1', 0

; ---------------------------------------------------------------------------
; Region list. The RP2350 may rewrite this (and fix the checksum) before the
; typewriter boots; see ww_module.c. Offset fixed at 0C0h.
; ---------------------------------------------------------------------------
        times   0C0h - ($ - $$) db 0
params:
        db      'WWDP'          ; magic
region_count:
        db      3
        db      0
regions:                        ; segment, paragraphs
        dw      0000h, 2000h    ; 00000-1FFFF  RAM (vectors, firmware data)
        dw      2000h, 6000h    ; 20000-7FFFF  includes X701 and 48000-4BFFF
        dw      8800h, 7800h    ; 88000-FFFFF  everything above our window
        times   MAX_REGIONS * 4 - ($ - regions) db 0

; ---------------------------------------------------------------------------
; Entry: far-called by the boot ROM with AL = a boot-mode value.
; Registers used:  ES = window, DX = current segment, BP = paragraphs left,
;                  BL = running sum, AH bit 0 = flow control abandoned,
;                  DI = region list pointer (CS-relative)
; ---------------------------------------------------------------------------
entry:
        pushf
        push    ax
        push    bx
        push    cx
        push    dx
        push    si
        push    di
        push    bp
        push    ds
        push    es
        sti                     ; keep the system tick running
        cld

        mov     bx, WIN_SEG
        mov     es, bx
        mov     byte [es:MB_CMD], 'B'
        mov     [es:MB_ARG], al
        xor     ah, ah          ; flow control active

        mov     di, regions
        mov     cl, [cs:region_count]
        xor     ch, ch
        cmp     cx, MAX_REGIONS
        jbe     .next_region
        mov     cx, MAX_REGIONS

.next_region:
        jcxz    .done
        push    cx
        mov     dx, [cs:di]     ; segment
        mov     bp, [cs:di+2]   ; paragraphs
        add     di, 4

        mov     byte [es:MB_CMD], 'R'
        mov     [es:MB_ARG], dl
        mov     [es:MB_ARG], dh
        push    ax
        mov     ax, bp
        mov     [es:MB_ARG], al
        mov     [es:MB_ARG], ah
        pop     ax
        xor     bl, bl          ; region sum

.next_para:
        or      bp, bp
        jz      .end_region
        call    wait_flow
        mov     ds, dx
        xor     si, si
        mov     cx, 16
.copy:
        lodsb
        mov     [es:MB_DATA], al
        add     bl, al
        loop    .copy
        inc     dx
        dec     bp
        jmp     .next_para

.end_region:
        mov     byte [es:MB_CMD], 'E'
        mov     [es:MB_ARG], bl
        pop     cx
        dec     cx
        jmp     .next_region

.done:
        mov     byte [es:MB_CMD], 'Z'
        pop     es
        pop     ds
        pop     bp
        pop     di
        pop     si
        pop     dx
        pop     cx
        pop     bx
        pop     ax
        popf
        retf

; Wait while FLOW reads 00. If it stays 00 for about half a second, stop
; using flow control for the rest of the dump so the typewriter still boots.
wait_flow:
        test    ah, 1
        jnz     .go
        push    cx
        mov     cx, 0FFFFh
.poll:
        cmp     byte [es:MB_FLOW], 0
        jne     .ok
        loop    .poll
        or      ah, 1
        mov     byte [es:MB_CMD], 'T'
.ok:
        pop     cx
.go:
        ret
