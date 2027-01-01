/*
 * ww_rpc.c - see ww_rpc.h and module8088/rpc.asm.
 */
#include "ww_rpc.h"

#include <stdio.h>
#include <string.h>

#include "pico/time.h"
#include "ww_bus.h"
#include "ww_lpt.h"
#include "ww_usbkbd.h"

#define REQ_OFFSET 0x7E00u
#define REP_OFFSET 0x7E40u
#define REP_SEQ    0x7E50u
#define KEY_OFFSET 0x7E60u   /* AX, BX of each key the typewriter reads (INT 4Ah AH=00) */
#define CTRL_OFFSET 0x7E70u  /* bit 0: the module swallows every key */
#define HOTKEY_OFFSET 0x7E71u /* 4 x (AL, key code): keys the module always swallows */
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

/* ---- Duplex and USB keyboard mode --------------------------------------
 * The rpc module reads a control byte at 7E70:
 *   bit 0  swallow every key (half duplex): the typewriter is told there was
 *          none, so it does not act on it
 *   bit 1  swallow every Code combination (set in USB keyboard mode, so Code
 *          belongs to the computer and the typewriter runs none of its own
 *          Code functions)
 * and always swallows the Code combinations in the hotkey table at 7E71
 * ((AL, key code) pairs; FFh never matches a key code), so the typewriter
 * never acts on the mode switches. Keys are reported either way. */
#define KEY_3 0x11          /* key codes (see key_layout). Code+1 is left
                             * alone: it turns the typewriter's Spell Check
                             * on and off. */
#define KEY_2 0x09
#define KEY_7 0x21
#define KEY_8 0x29
#define KEY_9 0x31
#define KEY_0 0x39
static const uint8_t hotkeys[8] = {0x1B, KEY_3, 0x1B, KEY_2, 0xFF, 0xFF, 0xFF, 0xFF};

/* HID modifier bits */
#define MOD_CTRL  0x01
#define MOD_SHIFT 0x02
#define MOD_ALT   0x04      /* Option on a Mac */
#define MOD_GUI   0x08      /* Command on a Mac */

static bool half_duplex;            /* the "halfduplex" command */
static ww_kbd_mode_t kbd_mode;
static uint8_t code_mod = MOD_GUI;  /* what Code+key adds: Command, or Control */
static uint8_t latched;             /* one-shot modifiers for the next key */
static bool fkey_next;              /* Code+0: the next key is an F-key */

static void apply_duplex(void) {
    uint8_t ctrl = 0;
    if (kbd_mode == WW_KBD_HALF || (kbd_mode == WW_KBD_OFF && half_duplex))
        ctrl |= 1;
    if (kbd_mode != WW_KBD_OFF)
        ctrl |= 2;
    ww_bus_poke_rom(CTRL_OFFSET, ctrl);
}

void ww_rpc_init_window(void) {
    for (unsigned i = 0; i < sizeof hotkeys; i++)
        ww_bus_poke_rom(HOTKEY_OFFSET + i, hotkeys[i]);
    apply_duplex();
}

void ww_rpc_set_halfduplex(bool on) { half_duplex = on; apply_duplex(); }
bool ww_rpc_halfduplex(void) { return half_duplex; }

const char *ww_rpc_kbd_mode_name(ww_kbd_mode_t m) {
    return m == WW_KBD_FULL ? "full" : m == WW_KBD_HALF ? "half" : "off";
}

void ww_rpc_set_kbd_mode(ww_kbd_mode_t m) {
    kbd_mode = m;
    latched = 0;
    fkey_next = false;
    apply_duplex();
    printf("#M usbkbd %s%s\n", ww_rpc_kbd_mode_name(m),
           m != WW_KBD_OFF && !ww_usbkbd_connected() ? " (no USB host)" : "");
}

ww_kbd_mode_t ww_rpc_kbd_mode(void) { return kbd_mode; }

void ww_rpc_set_code_ctrl(bool ctrl) { code_mod = ctrl ? MOD_CTRL : MOD_GUI; }
bool ww_rpc_code_ctrl(void) { return code_mod == MOD_CTRL; }

static void report_latch(void) {
    printf("#M usbkbd next:%s%s%s%s%s\n", latched & MOD_CTRL ? " control" : "",
           latched & MOD_ALT ? " option" : "", latched & MOD_GUI ? " command" : "",
           fkey_next ? " f-key" : "", latched || fkey_next ? "" : " (none)");
}

/* HID usage codes for the typewriter's named keys, plain and with Code.
 * Correct (the lift-off key) and Backspace both send Backspace. With Code:
 * Correct = Escape, Backspace = forward Delete, and the arrows give Page Up,
 * Page Down, Home and End, as fn+arrows does on a Mac. */
static uint8_t named_key_usage(uint8_t code, bool with_code) {
    switch (code) {
    case 0x47: return 0x2C;                       /* space */
    case 0x4A: return 0x2B;                       /* tab */
    case 0x4F: return with_code ? 0x29 : 0x2A;    /* correct: Escape / Backspace */
    case 0x50: return with_code ? 0x4C : 0x2A;    /* backspace: Delete / Backspace */
    case 0x55: return 0x28;                       /* return: Enter */
    case 0x56: return with_code ? 0x4B : 0x52;    /* up: Page Up / Up */
    case 0x57: return with_code ? 0x4A : 0x50;    /* left: Home / Left */
    case 0x6D: return with_code ? 0x4E : 0x51;    /* down: Page Down / Down */
    case 0x6F: return with_code ? 0x4D : 0x4F;    /* right: End / Right */
    default:   return 0;
    }
}

/* The typewriter's nine characters that are not ASCII stand in for the nine
 * ASCII characters its keyboard lacks, in pairs that sit on one key the way
 * they do on a US Mac keyboard:
 *   1/2 1/4 -> { }    superscript 2 3 -> < >    section, pilcrow -> \ |
 *   plus-minus, degree -> ` ~                   cent (Shift+6) -> ^        */
static char typewriter_extra(uint8_t ebcdic) {
    switch (ebcdic) {
    case 0xB8: return '{';      /* 1/2 */
    case 0xB7: return '}';      /* 1/4 */
    case 0xEA: return '<';      /* superscript 2 */
    case 0xFA: return '>';      /* superscript 3 */
    case 0xB5: return '\\';     /* section */
    case 0xB6: return '|';      /* pilcrow */
    case 0x8F: return '`';      /* plus-minus */
    case 0x90: return '~';      /* degree */
    case 0xB0: return '^';      /* cent */
    default:   return 0;
    }
}

/* F1-F12 after Code+0: the keys 1-9, 0, -, = (the top row). */
static uint8_t fkey_usage(char ch) {
    if (ch >= '1' && ch <= '9') return (uint8_t)(0x3A + (ch - '1'));
    if (ch == '0') return 0x43;
    if (ch == '-') return 0x44;
    if (ch == '=') return 0x45;
    return 0;
}

/* Send one key with the latched modifiers added, then clear the latch. */
static void send_key(uint8_t mods, uint8_t usage) {
    ww_usbkbd_tap(mods | latched, usage);
    if (latched || fkey_next) {
        latched = 0;
        fkey_next = false;
    }
}

/* Type one typewriter key on the USB keyboard. */
static void usb_type_key(uint8_t al, uint8_t ah, uint8_t code) {
    uint8_t mods, usage;
    if (al == 0x1B) {                            /* a Code combination */
        uint8_t latch = code == KEY_7 ? MOD_CTRL : code == KEY_8 ? MOD_ALT
                      : code == KEY_9 ? MOD_GUI : 0;
        if (latch) {                             /* one-shot modifier; again = cancel */
            latched ^= latch;
            report_latch();
            return;
        }
        if (code == KEY_0) {                     /* the next key is an F-key */
            fkey_next = !fkey_next;
            report_latch();
            return;
        }
        if ((usage = named_key_usage(code, true)) != 0) {
            send_key(0, usage);
            return;
        }
        /* Code+key = Command+key (or Control+key), with Shift if held. The
         * key is named by its unshifted character. */
        char ch = code < 0x40 ? ebcdic_to_ascii(key_layout[code]) : 0;
        if (ch && ww_usbkbd_ascii_key(ch, &mods, &usage))
            send_key((uint8_t)(code_mod | (ah & 0x02 ? MOD_SHIFT : 0)), usage);
        return;
    }
    if ((al == 0x2B || al == 0x40) && (usage = named_key_usage(code, false)) != 0) {
        send_key(0, usage);
        return;
    }
    if (al == 0x2B)
        return;                                  /* other function keys */
    char ch = ebcdic_to_ascii(al);
    if (!ch)
        ch = typewriter_extra(al);
    if (!ch)
        return;
    if (fkey_next && (usage = fkey_usage(ch)) != 0) {
        send_key(0, usage);
        return;
    }
    if (ww_usbkbd_ascii_key(ch, &mods, &usage))
        send_key(mods, usage);
}

static void report_key(uint8_t al, uint8_t ah, uint8_t bl, uint8_t bh) {
    uint8_t code = bh & 0x7f;
    const char *name = key_name(code);
    if (bh & 0x80 || code == 0x5F || code == 0x67)
        return;                                  /* releases, Shift, Code */
    if (al == 0x1B && (code == KEY_3 || code == KEY_2)) {
        /* Code+3 / Code+2: USB keyboard mode, full or half duplex. The same
         * combination again turns it off; the other one switches. */
        ww_kbd_mode_t want = code == KEY_3 ? WW_KBD_FULL : WW_KBD_HALF;
        printf("#K code+%c fn=%02x\n", code == KEY_3 ? '3' : '2', bl);
        ww_rpc_set_kbd_mode(kbd_mode == want ? WW_KBD_OFF : want);
        return;
    }
    if (kbd_mode != WW_KBD_OFF)
        usb_type_key(al, ah, code);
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
