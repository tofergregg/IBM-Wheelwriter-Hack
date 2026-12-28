/*
 * ww_rpc.c - see ww_rpc.h and module8088/rpc.asm.
 */
#include "ww_rpc.h"

#include <stdio.h>
#include <string.h>

#include "pico/time.h"
#include "ww_bus.h"
#include "ww_lpt.h"

#define REQ_OFFSET 0x7E00u
#define REP_OFFSET 0x7E40u
#define REP_SEQ    0x7E50u
#define KEY_OFFSET 0x7E60u   /* AX, BX of each key the typewriter reads (INT 4Ah AH=00) */
#define QUEUE_LEN  256u
#define REPLY_TIMEOUT_US 5000000

/* The typewriter's own character code is EBCDIC, code page 500: INT 6Bh
 * AH=07 takes an EBCDIC character in AL and translates it to a printwheel
 * position itself (through INT 3Ah AH=05). Checked against the EBCDIC table at
 * 0000:0D22 in the Wheelwriter 30's RAM, which matches the Wheelwriter 6
 * project's asciiTrans[] on all 85 characters both define, but only under
 * cp500. EBCDIC 40h is space. */
static const uint8_t ascii_to_ebcdic[0x5f] = {  /* ASCII 20h-7Eh -> EBCDIC cp500 */
    0x40, 0x4f, 0x7f, 0x7b, 0x5b, 0x6c, 0x50, 0x7d, 0x4d, 0x5d, 0x5c, 0x4e,
    0x6b, 0x60, 0x4b, 0x61, 0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7,
    0xf8, 0xf9, 0x7a, 0x5e, 0x4c, 0x7e, 0x6e, 0x6f, 0x7c, 0xc1, 0xc2, 0xc3,
    0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xd1, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6,
    0xd7, 0xd8, 0xd9, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0x4a,
    0xe0, 0x5a, 0x5f, 0x6d, 0x79, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87,
    0x88, 0x89, 0x91, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0xa2,
    0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xc0, 0xbb, 0xd0, 0xa1,
};

static ww_rpc_req_t queue[QUEUE_LEN];
static uint32_t q_head, q_tail;
static bool outstanding;
static uint8_t seq, sent_seq;
static absolute_time_t sent_at;
static uint8_t reply[0x10];
static uint8_t key[4];

bool ww_rpc_detect(const uint8_t *img, uint32_t len) {
    return len > 0xC4 && img[0] == 0x55 && img[1] == 0xAA && memcmp(img + 0xC0, "WWRP", 4) == 0;
}

bool ww_rpc_queue(const ww_rpc_req_t *r) {
    uint32_t next = (q_tail + 1) % QUEUE_LEN;
    if (next == q_head)
        return false;
    queue[q_tail] = *r;
    q_tail = next;
    return true;
}

uint32_t ww_rpc_print(const char *s) {
    uint32_t n = 0;
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c < 0x20 || c > 0x7e)
            continue;
        /* AH=07: AL = EBCDIC character, CL=FFh = the character's own width,
         * CH=0 = advance after printing, DH=80h = attributes as given (bit 6
         * clear = AL is a character to translate, not a raw wheel code). */
        ww_rpc_req_t r = {.intno = 0x6B, .ax = (uint16_t)(0x0700 | ascii_to_ebcdic[c - 0x20]),
                          .cx = 0x00FF, .dx = 0x8000};
        if (!ww_rpc_queue(&r))
            break;
        n++;
    }
    return n;
}

static void poke16(uint32_t off, uint16_t v) {
    ww_bus_poke_rom(off, v & 0xff);
    ww_bus_poke_rom(off + 1, v >> 8);
}

/* Keys, as INT 4Ah AH=00 returns them (decoded from logs, 2026-12-14):
 *   BH = physical key code, bit 7 set = release (only some keys report one).
 *   AL = the character in EBCDIC for character keys (Shift already applied);
 *        2Bh for a function or modifier key; 1Bh for a Code combination,
 *        with BL = the Code function value.
 *   AH = flags: bit 1 = Shift held, bit 5 = keyboard buffer now empty.
 * Releases and the Shift and Code keys themselves are not reported. */
static const char *key_name(uint8_t code) {
    switch (code) {
    case 0x47: return "space";
    case 0x4A: return "tab";
    case 0x4F: return "correct";
    case 0x50: return "backspace";
    case 0x55: return "return";
    case 0x56: return "up";
    case 0x57: return "left";
    case 0x6D: return "down";
    case 0x6F: return "right";
    case 0x5F: return "shift";
    case 0x67: return "code";
    default:   return NULL;
    }
}

/* Character keys 00h-3Fh, unshifted, in EBCDIC: the typewriter's layout table
 * at 0000:0E22 in RAM (the shifted half follows at 0E62; a ROM copy is at
 * 4000:0D4D). 00 = not a character key. Used to name Code combinations. */
static const uint8_t key_layout[0x40] = {
    0x8f, 0xf1, 0x98, 0x00, 0x81, 0x00, 0xa9, 0xb5, 0x00, 0xf2, 0xa6, 0x00, 0xa2, 0x00, 0xa7, 0x00,
    0x00, 0xf3, 0x85, 0x00, 0x84, 0x00, 0x83, 0x00, 0xf5, 0xf4, 0x99, 0xa3, 0x86, 0x87, 0xa5, 0x82,
    0xf6, 0xf7, 0xa4, 0xa8, 0x91, 0x88, 0x94, 0x95, 0x7e, 0xf8, 0x89, 0x5a, 0x92, 0x00, 0x6b, 0x00,
    0x00, 0xf9, 0x96, 0x00, 0x93, 0x00, 0x4b, 0x00, 0x60, 0xf0, 0x97, 0xb8, 0x5e, 0x7d, 0xea, 0x61,
};

static char ebcdic_to_ascii(uint8_t e) {
    for (int i = 0; i < 0x5f; i++)
        if (ascii_to_ebcdic[i] == e)
            return (char)(0x20 + i);
    return 0;
}

static void report_key(uint8_t al, uint8_t ah, uint8_t bl, uint8_t bh) {
    uint8_t code = bh & 0x7f;
    const char *name = key_name(code);
    if (bh & 0x80 || code == 0x5F || code == 0x67)
        return;                                  /* releases, Shift, Code */
    if (al == 0x1B) {
        char ch = code < 0x40 ? ebcdic_to_ascii(key_layout[code]) : 0;
        if (ch)
            printf("#K code+%c fn=%02x\n", ch, bl);
        else if (name)
            printf("#K code+%s fn=%02x\n", name, bl);
        else
            printf("#K code key=%02x fn=%02x\n", code, bl);
    }
    else if ((al == 0x2B || al == 0x40) && name)
        printf("#K key %s\n", name);
    else if (al == 0x2B)
        printf("#K key key=%02x\n", code);
    else if (ebcdic_to_ascii(al))
        printf("#K char %c\n", ebcdic_to_ascii(al));
    else
        printf("#K raw AX=%02x%02x BX=%02x%02x\n", ah, al, bh, bl);
}

void ww_rpc_window_write(uint32_t off, uint8_t data) {
    if (off >= REP_OFFSET && off < REP_OFFSET + sizeof reply) {
        reply[off - REP_OFFSET] = data;
    } else if (off == REP_SEQ) {
        uint16_t r[8];
        for (int i = 0; i < 8; i++)
            r[i] = reply[2 * i] | (reply[2 * i + 1] << 8);
        printf("#C %u AX=%04x BX=%04x CX=%04x DX=%04x SI=%04x DI=%04x ES=%04x FL=%04x%s\n",
               data, r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7],
               data == sent_seq ? "" : " (unexpected sequence number)");
        if (data == sent_seq)
            outstanding = false;
    } else if (off >= KEY_OFFSET && off < KEY_OFFSET + sizeof key) {
        key[off - KEY_OFFSET] = data;
        if (off == KEY_OFFSET + 3)
            report_key(key[0], key[1], key[2], key[3]);
    } else {
        printf("log mem %05lx %02x\n", (unsigned long)(0x80000u + off), data);
    }
}

void ww_rpc_poll(void) {
    if (outstanding) {
        if (absolute_time_diff_us(sent_at, get_absolute_time()) > REPLY_TIMEOUT_US) {
            printf("#C %u timeout: no reply (module not loaded, or line 5 masked?)\n", sent_seq);
            outstanding = false;
        }
        return;
    }
    if (q_head == q_tail || !ww_lpt_idle_ready())
        return;
    const ww_rpc_req_t *r = &queue[q_head];
    q_head = (q_head + 1) % QUEUE_LEN;
    sent_seq = ++seq;
    ww_bus_poke_rom(REQ_OFFSET + 1, r->intno);
    poke16(REQ_OFFSET + 2, r->ax);
    poke16(REQ_OFFSET + 4, r->bx);
    poke16(REQ_OFFSET + 6, r->cx);
    poke16(REQ_OFFSET + 8, r->dx);
    poke16(REQ_OFFSET + 0x0A, r->si);
    poke16(REQ_OFFSET + 0x0C, r->di);
    poke16(REQ_OFFSET + 0x0E, r->es);
    poke16(REQ_OFFSET + 0x10, r->ds);
    ww_bus_poke_rom(REQ_OFFSET, sent_seq);
    outstanding = true;
    sent_at = get_absolute_time();
    ww_lpt_kick();
}

static uint16_t lf_units = 32;   /* single spacing: 2 x half-line (CH from INT 6Bh AH=0B) */

void ww_rpc_set_line_feed(uint16_t units) { lf_units = units; }
uint16_t ww_rpc_line_feed(void) { return lf_units; }

uint32_t ww_rpc_newline(void) {
    /* Carriage return: absolute move (AH=09, AL=2) to position 0, the left
     * margin at power-on. Line feed: AH=0A, AL=80h = forward, DX = lf_units
     * (32 = single spacing, 2 x the half-line from AH=0B). */
    ww_rpc_req_t cr = {.intno = 0x6B, .ax = 0x0902, .cx = 0};
    ww_rpc_req_t lf = {.intno = 0x6B, .ax = 0x0A80, .dx = lf_units};
    return (uint32_t)ww_rpc_queue(&cr) + (uint32_t)ww_rpc_queue(&lf);
}

/* ---- Bidirectional printing ---------------------------------------------
 * With bidi on, println alternates direction: even lines print left to right
 * from the margin; odd lines move the carrier to where the line ends and print
 * the characters in reverse with DH bit 4 set (escape left). Both directions
 * use a fixed escapement of `pitch` units so the two kinds of line line up
 * (10 = 12-pitch wheel, 12 = 10-pitch wheel). rtl_start_adjust shifts where a
 * right-to-left line begins, in case the firmware escapes before the strike. */
static bool bidi = false;
static bool next_rtl = false;
static uint8_t pitch = 10;
static int16_t rtl_adjust = 0;

void ww_rpc_set_bidi(bool on) { bidi = on; next_rtl = false; }
bool ww_rpc_bidi(void) { return bidi; }
void ww_rpc_set_pitch(uint8_t units) { pitch = units; }
uint8_t ww_rpc_pitch(void) { return pitch; }
void ww_rpc_set_rtl_adjust(int16_t units) { rtl_adjust = units; }
int16_t ww_rpc_rtl_adjust(void) { return rtl_adjust; }

static bool queue_char(unsigned char c, uint16_t cx, uint16_t dx) {
    ww_rpc_req_t r = {.intno = 0x6B, .ax = (uint16_t)(0x0700 | ascii_to_ebcdic[c - 0x20]),
                      .cx = cx, .dx = dx};
    return ww_rpc_queue(&r);
}

uint32_t ww_rpc_println(const char *s) {
    if (!bidi)
        return ww_rpc_print(s) + ww_rpc_newline();

    /* printable characters only, trailing spaces dropped */
    char buf[160];
    size_t n = 0;
    for (; *s && n < sizeof buf; s++)
        if ((unsigned char)*s >= 0x20 && (unsigned char)*s <= 0x7e)
            buf[n++] = *s;
    while (n && buf[n - 1] == ' ')
        n--;

    uint32_t calls = 0;
    ww_rpc_req_t lf = {.intno = 0x6B, .ax = 0x0A80, .dx = lf_units};
    if (n == 0) {
        calls += ww_rpc_queue(&lf);
        return calls;
    }
    if (!next_rtl) {
        ww_rpc_req_t cr = {.intno = 0x6B, .ax = 0x0902, .cx = 0};
        calls += ww_rpc_queue(&cr);
        for (size_t i = 0; i < n; i++)
            calls += queue_char((unsigned char)buf[i], pitch, 0x8000);
    } else {
        int32_t start = (int32_t)(n - 1) * pitch + rtl_adjust;
        if (start < 0) start = 0;
        ww_rpc_req_t go = {.intno = 0x6B, .ax = 0x0902, .cx = (uint16_t)start};
        calls += ww_rpc_queue(&go);
        /* The leftmost character is printed with CH=1 (no escapement): an
         * escape left from position 0 would go past the carrier's zero, and
         * the firmware drops the whole character when it does. */
        for (size_t i = n; i-- > 0;)
            calls += queue_char((unsigned char)buf[i], i ? pitch : (uint16_t)(0x0100 | pitch), 0x9000);
    }
    calls += ww_rpc_queue(&lf);
    next_rtl = !next_rtl;
    return calls;
}
