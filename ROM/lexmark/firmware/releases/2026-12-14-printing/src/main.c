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
    } else if (strncmp(line, "rtladj ", 7) == 0) {
        ww_rpc_set_rtl_adjust((int16_t)strtol(line + 7, NULL, 10));
        printf("#OK rtladj %d units\n", (int)ww_rpc_rtl_adjust());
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

/* True if ALE toggled during a short poll. The bus runs an 800 ns cycle while
 * the typewriter is on, so 20 us is plenty. */
static bool bus_active(void) {
    const uint32_t ale = 1u << WW_PIN_ALE;
    uint32_t first = gpio_get_all() & ale;
    absolute_time_t end = make_timeout_time_us(20);
    while (!time_reached(end))
        if ((gpio_get_all() & ale) != first)
            return true;
    return false;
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
    if (!image_is_dump)
        ww_lpt_init(WW_IRQ_PIN);

    absolute_time_t next_heartbeat = make_timeout_time_ms(2000);
    /* Switching the typewriter off has been seen to stop USB output while the
     * CPU keeps running. Once the bus has been active and then stops for a
     * second, reboot: USB re-enumerates and the host tools can reconnect. */
    bool bus_seen = false;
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
        watchdog_update();
        if (time_reached(next_bus_check)) {
            next_bus_check = make_timeout_time_ms(100);
            if (bus_active()) {
                if (!bus_seen)
                    printf("#P bus started\n");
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
