/*
 * main.c - Wheelwriter Interface firmware: bring-up and memory dump.
 *
 * Serves an option-module image in the 0x80000 window (by default the dump
 * module from module8088/), turns the module's mailbox writes into text for
 * tools/wwdump.py, and accepts a few commands on the USB serial port:
 *
 *   regions SSSS:PPPP[,SSSS:PPPP...]   set the dump module's region list
 *                                      (hex segment : hex paragraphs)
 *   status                             one-line status report
 *   (and, with the rpc module, the commands in handle_command, including
 *   usbkbd off|full|half: the typewriter as a USB keyboard)
 *
 * Lines starting with '#' or 'D ' are protocol (see ww_dump.h); lines
 * starting with "log " report other writes to the window or to ports
 * 0x330/0x331.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pico/stdlib.h"
#include "hardware/watchdog.h"
#include "rom_image.h"
#include "ww_bus.h"
#include "ww_dump.h"
#include "ww_mailbox.h"
#include "ww_module.h"
#include "ww_pins.h"
#include "ww_lpt.h"
#include "ww_rpc.h"
#include "ww_usbkbd.h"

#define STALL_ABOVE   (WW_WRITE_RING_ENTRIES / 4)
#define RESUME_BELOW  (WW_WRITE_RING_ENTRIES / 16)

static uint8_t image[WW_ROM_WINDOW_SIZE];   /* RAM copy of what we serve */
static size_t image_len;
static bool image_is_dump;
static bool image_is_rpc;
static bool stalled;
static uint32_t writes_seen;

static void emit_line(const char *s) {
    puts(s);
}

/* Tell the dump module to pause when we are falling behind. Only the dump
 * module has a FLOW byte; other images must not be touched. */
static void update_flow(void) {
    if (!image_is_dump)
        return;
    uint32_t backlog = ww_bus_write_backlog();
    if (!stalled && backlog > STALL_ABOVE) {
        stalled = true;
        ww_bus_poke_rom(WW_MB_FLOW, 0x00);
    } else if (stalled && backlog < RESUME_BELOW) {
        stalled = false;
        ww_bus_poke_rom(WW_MB_FLOW, 0xFF);
    }
}

static void handle_write(const ww_write_t *w) {
    writes_seen++;
    if (ww_write_in_window(w)) {
        uint32_t off = w->addr - WW_ROM_WINDOW_BASE;
        if (image_is_dump && ww_dump_feed(off, w->data))
            return;
        if (image_is_rpc) {
            ww_rpc_window_write(off, w->data);
            return;
        }
        printf("log mem %05lx %02x\n", (unsigned long)w->addr, w->data);
    } else if (w->io && (w->addr == 0x330 || w->addr == 0x331)) {
        if (w->addr == 0x331 && !image_is_dump)
            ww_lpt_ctrl_write(w->data);
        printf("log out %04lx %02x\n", (unsigned long)w->addr, w->data);
    }
}

/* trace: sample the address of every bus cycle for a moment and print the
 * busiest ones. A CPU stuck in a loop (a failed self-test, or waiting for a
 * sensor) shows up as a handful of addresses with most of the samples; look
 * them up in the ROM. Each sample is taken while ALE is high, when AD0-7 and
 * A16-19 carry the address. Memory addresses are 20-bit linear; I/O cycles
 * are listed separately by port. */
#define TRACE_SAMPLES 32768
static uint32_t trace_buf[TRACE_SAMPLES];

static int cmp_u32(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

static void cmd_trace(void) {
    const uint32_t ale = 1u << WW_PIN_ALE, iom = 1u << WW_PIN_IO_M;
    unsigned n = 0;
    absolute_time_t give_up = make_timeout_time_ms(500);
    while (n < TRACE_SAMPLES && !time_reached(give_up)) {
        uint32_t spin = 0;
        while (!(gpio_get_all() & ale))
            if (++spin > 200000) goto done;          /* bus not running */
        uint32_t s = gpio_get_all();
        trace_buf[n++] = (s & 0xFFFFFu) | ((s & iom) ? 0x100000u : 0);
        spin = 0;
        while (gpio_get_all() & ale)
            if (++spin > 200000) goto done;          /* ALE stuck high */
    }
done:
    watchdog_update();
    if (n == 0) {
        printf("#T no bus cycles seen (is the typewriter on?)\n");
        return;
    }
    qsort(trace_buf, n, sizeof trace_buf[0], cmp_u32);
    /* Walk the sorted samples run by run, keeping the 24 longest runs. */
    enum { TOP = 24 };
    uint32_t top_val[TOP], top_cnt[TOP];
    unsigned ntop = 0, runs = 0;
    for (unsigned i = 0; i < n;) {
        unsigned j = i;
        while (j < n && trace_buf[j] == trace_buf[i]) j++;
        uint32_t cnt = j - i, val = trace_buf[i];
        runs++;
        i = j;
        if (ntop < TOP) { top_val[ntop] = val; top_cnt[ntop] = cnt; ntop++; }
        else {
            unsigned lo = 0;
            for (unsigned k = 1; k < TOP; k++) if (top_cnt[k] < top_cnt[lo]) lo = k;
            if (cnt > top_cnt[lo]) { top_val[lo] = val; top_cnt[lo] = cnt; }
        }
    }
    printf("#T %u samples, %u different addresses; busiest:\n", n, runs);
    for (unsigned k = 0; k < ntop; k++) {           /* print largest first */
        unsigned best = k;
        for (unsigned q = k + 1; q < ntop; q++) if (top_cnt[q] > top_cnt[best]) best = q;
        uint32_t tv = top_val[k], tc = top_cnt[k];
        top_val[k] = top_val[best]; top_cnt[k] = top_cnt[best];
        top_val[best] = tv; top_cnt[best] = tc;
        if (top_val[k] & 0x100000u)
            printf("#T io  port %04lx  %5lu\n", (unsigned long)(top_val[k] & 0xFFFFu), (unsigned long)top_cnt[k]);
        else
            printf("#T mem %05lx       %5lu\n", (unsigned long)top_val[k], (unsigned long)top_cnt[k]);
    }
    printf("#T end\n");
}

static void cmd_regions(char *args) {
    ww_region_t r[WW_DUMP_MAX_REGIONS];
    unsigned n = 0;
    for (char *tok = strtok(args, ", "); tok; tok = strtok(NULL, ", ")) {
        char *colon = strchr(tok, ':');
        if (!colon || n == WW_DUMP_MAX_REGIONS) {
            printf("#ERR regions: expected up to %u SSSS:PPPP pairs\n", WW_DUMP_MAX_REGIONS);
            return;
        }
        *colon = '\0';
        r[n].segment = (uint16_t)strtoul(tok, NULL, 16);
        r[n].paragraphs = (uint16_t)strtoul(colon + 1, NULL, 16);
        n++;
    }
    if (!ww_module_set_regions(image, sizeof image, r, n)) {
        printf("#ERR regions: the loaded image is not the dump module\n");
        return;
    }
    ww_bus_load_rom(image, image_len);
    printf("#OK regions %u\n", n);
}

static void handle_command(char *line) {
    while (isspace((unsigned char)*line))
        line++;
    if (strncmp(line, "regions", 7) == 0) {
        cmd_regions(line + 7);
    } else if (strcmp(line, "status") == 0) {
        printf("#S image=%u dump=%s backlog=%lu writes=%lu stalled=%d\n",
               (unsigned)image_len, image_is_dump ? "yes" : "no",
               (unsigned long)ww_bus_write_backlog(), (unsigned long)writes_seen, stalled);
    } else if (strncmp(line, "type ", 5) == 0) {
        /* Text to print, followed by CR LF. */
        uint32_t n = ww_lpt_queue((const uint8_t *)line + 5, strlen(line + 5));
        n += ww_lpt_queue((const uint8_t *)"\r\n", 2);
        printf("#OK type queued %lu bytes%s\n", (unsigned long)n,
               ww_lpt_enabled() ? "" : " (no interrupt pin: build with -DWW_IRQ_PIN=42)");
    } else if (strncmp(line, "send", 4) == 0) {
        /* Raw bytes in hex: send 1b 45 ... */
        uint8_t buf[64];
        uint32_t n = 0;
        for (char *tok = strtok(line + 4, " "); tok && n < sizeof buf; tok = strtok(NULL, " "))
            buf[n++] = (uint8_t)strtoul(tok, NULL, 16);
        printf("#OK send queued %lu bytes\n", (unsigned long)ww_lpt_queue(buf, n));
    } else if (strcmp(line, "irq on") == 0 || strcmp(line, "irq off") == 0) {
        ww_lpt_force_irq(line[5] == 'n');
    } else if (strncmp(line, "call ", 5) == 0) {
        /* call INT AX [BX CX DX SI DI ES DS], all hex */
        uint16_t v[9] = {0};
        unsigned n = 0;
        for (char *tok = strtok(line + 5, " "); tok && n < 9; tok = strtok(NULL, " "))
            v[n++] = (uint16_t)strtoul(tok, NULL, 16);
        ww_rpc_req_t r = {(uint8_t)v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8]};
        if (n < 2)
            printf("#ERR usage: call INT AX [BX CX DX SI DI ES DS] (hex)\n");
        else if (!image_is_rpc)
            printf("#ERR the served image is not the rpc module (-DWW_ROM_IMAGE=rpc)\n");
        else
            printf(ww_rpc_queue(&r) ? "#OK call queued\n" : "#ERR queue full\n");
    } else if (strncmp(line, "println", 7) == 0) {
        /* println TEXT: the text, then CR and LF. The reply counts every call
         * queued, so a host can wait for that many #C lines. */
        uint32_t n = ww_rpc_println(line[7] == ' ' ? line + 8 : "");
        printf("#OK println queued %lu calls\n", (unsigned long)n);
    } else if (strncmp(line, "lf", 2) == 0 && (line[2] == 0 || line[2] == ' ')) {
        if (line[2] == ' ') ww_rpc_set_line_feed((uint16_t)strtoul(line + 3, NULL, 10));
        printf("#OK lf %u units\n", (unsigned)ww_rpc_line_feed());
    } else if (strncmp(line, "bidi", 4) == 0 && (line[4] == 0 || line[4] == ' ')) {
        if (line[4] == ' ') ww_rpc_set_bidi(strcmp(line + 5, "on") == 0);
        printf("#OK bidi %s pitch=%u rtladj=%d\n", ww_rpc_bidi() ? "on" : "off",
               (unsigned)ww_rpc_pitch(), (int)ww_rpc_rtl_adjust());
    } else if (strncmp(line, "pitch ", 6) == 0) {
        ww_rpc_set_pitch((uint8_t)strtoul(line + 6, NULL, 10));
        printf("#OK pitch %u units\n", (unsigned)ww_rpc_pitch());
    } else if (strncmp(line, "halfduplex", 10) == 0 && (line[10] == 0 || line[10] == ' ')) {
        /* halfduplex on|off: keys are reported (#K) but the typewriter does
         * not act on them. The rpc module reads bit 0 of 8000:7E70. */
        if (line[10] == ' ')
            ww_rpc_set_halfduplex(strcmp(line + 11, "on") == 0);
        printf("#OK halfduplex %s%s\n", ww_rpc_halfduplex() ? "on" : "off",
               ww_rpc_kbd_mode() != WW_KBD_OFF ? " (usbkbd mode overrides it)" : "");
    } else if (strncmp(line, "usbkbd", 6) == 0 && (line[6] == 0 || line[6] == ' ')) {
        /* usbkbd off|full|half: type the typewriter's keys into the computer
         * as a USB keyboard (also Code+3 / Code+2 on the typewriter). */
        /* usbkbd code cmd|ctrl: what Code+key sends (Command or Control). */
        if (line[6] == ' ') {
            const char *a = line + 7;
            if (strcmp(a, "full") == 0) ww_rpc_set_kbd_mode(WW_KBD_FULL);
            else if (strcmp(a, "half") == 0) ww_rpc_set_kbd_mode(WW_KBD_HALF);
            else if (strcmp(a, "off") == 0) ww_rpc_set_kbd_mode(WW_KBD_OFF);
            else if (strcmp(a, "code cmd") == 0) ww_rpc_set_code_ctrl(false);
            else if (strcmp(a, "code ctrl") == 0) ww_rpc_set_code_ctrl(true);
            else { printf("#ERR usage: usbkbd [off|full|half|code cmd|code ctrl]\n"); return; }
        }
        printf("#OK usbkbd %s code=%s host=%s\n", ww_rpc_kbd_mode_name(ww_rpc_kbd_mode()),
               ww_rpc_code_ctrl() ? "ctrl" : "cmd", ww_usbkbd_connected() ? "yes" : "no");
    } else if (strncmp(line, "rtladj ", 7) == 0) {
        ww_rpc_set_rtl_adjust((int16_t)strtol(line + 7, NULL, 10));
        printf("#OK rtladj %d units\n", (int)ww_rpc_rtl_adjust());
    } else if (strcmp(line, "trace") == 0) {
        cmd_trace();
    } else if (strcmp(line, "resync") == 0) {
        ww_bus_resync();
        printf("#OK resync\n");
    } else if (strcmp(line, "nl") == 0) {
        printf("#OK nl queued %lu calls\n", (unsigned long)ww_rpc_newline());
    } else if (strncmp(line, "print ", 6) == 0) {
        printf("#OK print queued %lu characters\n", (unsigned long)ww_rpc_print(line + 6));
    } else if (strncmp(line, "ms ", 3) == 0) {
        /* ms N: move the carrier N units (negative = left), INT 6Bh AH=09 */
        long n = strtol(line + 3, NULL, 10);
        ww_rpc_req_t r = {.intno = 0x6B, .ax = (uint16_t)(n < 0 ? 0x0900 : 0x0901),
                          .cx = (uint16_t)(n < 0 ? -n : n)};
        printf(ww_rpc_queue(&r) ? "#OK ms queued\n" : "#ERR queue full\n");
    } else if (strcmp(line, "init") == 0) {
        ww_lpt_init_pulse();
        printf("#OK init queued\n");
    } else if (strcmp(line, "lpt") == 0) {
        ww_lpt_status();
    } else if (*line) {
        printf("#ERR unknown command: %s\n", line);
    }
}

static void poll_usb_input(void) {
    static char buf[160];
    static unsigned n;
    int c;
    while ((c = getchar_timeout_us(0)) != PICO_ERROR_TIMEOUT) {
        if (c == '\r' || c == '\n') {
            buf[n] = '\0';
            if (n)
                handle_command(buf);
            n = 0;
        } else if (n < sizeof buf - 1) {
            buf[n++] = (char)c;
        }
    }
}

/* Bring-up: a hard fault leaves a marker for the next boot to report. The
 * watchdog (fed by the main loop) then resets the chip. */
#define FAULT_MARK 0xFA17u
#define BUSOFF_MARK 0xB0FFu
void isr_hardfault(void) {
    watchdog_hw->scratch[0] = FAULT_MARK;
    for (;;)
        __asm volatile("nop");
}

/* True if the typewriter's bus is running: ALE must toggle at least 40 times
 * in 100 us. The bus runs an 800 ns cycle (about 250 transitions in 100 us);
 * while the typewriter is off ALE floats, and noise can toggle it now and
 * then, which a single-edge test would mistake for a running bus. */
static bool bus_active(void) {
    const uint32_t ale = 1u << WW_PIN_ALE;
    uint32_t last = gpio_get_all() & ale;
    unsigned toggles = 0;
    absolute_time_t end = make_timeout_time_us(100);
    while (!time_reached(end)) {
        uint32_t now = gpio_get_all() & ale;
        if (now != last) {
            last = now;
            if (++toggles >= 40)
                return true;
        }
    }
    return false;
}

/* True if ww_drive's FIFO stays full: the bus state machines are out of step
 * (see ww_bus_resync). In step, the FIFO holds 0 or 1 entries. */
static bool bus_out_of_step(void) {
    for (int i = 0; i < 8; i++) {
        if (ww_bus_drive_backlog() < 4)
            return false;
        busy_wait_us(5);
    }
    return true;
}

int main(void) {
    /* Scratch registers survive a watchdog reset but not a power-on reset, so
     * the markers alone say why we restarted. */
    const bool wd_reset = watchdog_hw->reason != 0;
    const bool faulted = watchdog_hw->scratch[0] == FAULT_MARK;
    const bool bus_off = watchdog_hw->scratch[0] == BUSOFF_MARK;
    watchdog_hw->scratch[0] = 0;
    stdio_init_all();
    watchdog_enable(3000, true);
    /* Onboard LED (GPIO23) toggles with each heartbeat, so a running CPU is
     * visible even when USB output has stopped. */
    gpio_init(23);
    gpio_set_dir(23, GPIO_OUT);
    const char *reset_cause = faulted ? "hardfault" : bus_off ? "bus-off" : wd_reset ? "watchdog" : "power";

    image_len = ww_rom_image_len < sizeof image ? ww_rom_image_len : sizeof image;
    memcpy(image, ww_rom_image, image_len);
    image_is_dump = ww_module_is_dump(image, image_len);
    image_is_rpc = ww_rpc_detect(image, image_len);
    ww_dump_init(emit_line);

    if (!ww_bus_init()) {
        for (;;) {
            printf("#ERR ww_bus_init failed: a PIO program could not be placed\n");
            sleep_ms(1000);
        }
    }
    ww_bus_load_rom(image, image_len);
    /* The window beyond the image reads FFh: write the rpc module's duplex
     * byte (start in full duplex) and its hotkey table. */
    if (image_is_rpc)
        ww_rpc_init_window();
    if (!image_is_dump)
        ww_lpt_init(WW_IRQ_PIN);

    absolute_time_t next_heartbeat = make_timeout_time_ms(2000);
    /* Switching the typewriter off has been seen to stop USB output while the
     * CPU keeps running. Once the bus has been active and then stops for a
     * second, reboot: USB re-enumerates and the host tools can reconnect. */
    bool bus_seen = false;
    uint32_t resyncs = 0;
    (void)resyncs;
    absolute_time_t bus_last = get_absolute_time();
    absolute_time_t next_bus_check = make_timeout_time_ms(100);
    for (;;) {
        ww_write_t w;
        while (ww_bus_get_write(&w)) {
            update_flow();
            handle_write(&w);
        }
        update_flow();
        poll_usb_input();
        (void)ww_bus_reads_answered();
        ww_lpt_poll();
        if (image_is_rpc)
            ww_rpc_poll();
        ww_usbkbd_poll();
        watchdog_update();
        if (time_reached(next_bus_check)) {
            /* Every 10 ms until the bus starts, so we resync well before the
             * boot ROM looks for option modules; then every 100 ms. */
            next_bus_check = make_timeout_time_ms(bus_seen ? 100 : 10);
            if (bus_active()) {
                if (!bus_seen) {
                    /* Noise on the floating bus while the typewriter was off
                     * may have put the state machines out of step. */
                    ww_bus_resync();
                    printf("#P bus started: state machines resynchronized\n");
                }
#ifndef WW_LISTEN_ONLY
                else if (bus_out_of_step()) {
                    ww_bus_resync();
                    resyncs++;
                    printf("#P bus state machines were out of step: resynchronized (%lu)\n",
                           (unsigned long)resyncs);
                }
#endif
                bus_seen = true;
                bus_last = get_absolute_time();
            } else if (bus_seen &&
                       absolute_time_diff_us(bus_last, get_absolute_time()) > 1000000) {
                printf("#P bus stopped (typewriter off): rebooting to reset USB\n");
                sleep_ms(100);
                watchdog_hw->scratch[0] = BUSOFF_MARK;
                watchdog_reboot(0, 0, 0);
                for (;;)
                    ;
            }
        }
        if (time_reached(next_heartbeat)) {
#ifdef WW_LISTEN_ONLY
            const char *mode = "listen-only";
#else
            const char *mode = "drive";
#endif
            /* gpio_get reads the pad whatever function owns it. */
            printf("#H up=%lus reset=%s mode=%s image=%u dump=%s writes=%lu reads=%lu dir=%d oe_n=%d\n",
                   (unsigned long)(to_ms_since_boot(get_absolute_time()) / 1000), reset_cause, mode,
                   (unsigned)image_len, image_is_dump ? "yes" : "no",
                   (unsigned long)writes_seen, (unsigned long)ww_bus_reads_answered(),
                   gpio_get(WW_PIN_XCVR_DIR),
                   gpio_get(WW_PIN_XCVR_OE_N));
            gpio_xor_mask(1u << 23);
            ww_bus_print_diag();
            next_heartbeat = make_timeout_time_ms(2000);
        }
    }
}
