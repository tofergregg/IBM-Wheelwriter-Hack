/*
 * ww_dump.c - mailbox protocol parser for the dump module. See ww_dump.h.
 */
#include "ww_dump.h"
#include "ww_mailbox.h"

#include <stdio.h>

#define LINE_BYTES 32

static ww_emit_fn emit;

static uint8_t cmd;          /* command whose arguments we are collecting */
static uint8_t args[4];
static unsigned nargs, want_args;

static char line[8 + LINE_BYTES * 2];
static unsigned line_bytes;

static uint8_t region_sum;
static uint32_t region_count;

static const char hex[] = "0123456789abcdef";

static void flush_data(void) {
    if (line_bytes) {
        line[2 + line_bytes * 2] = '\0';
        emit(line);
        line_bytes = 0;
    }
}

static void emitf_args(void) {
    char buf[64];
    flush_data();
    switch (cmd) {
    case WW_CMD_BEGIN:
        snprintf(buf, sizeof buf, "#B %02x", args[0]);
        break;
    case WW_CMD_REGION:
        snprintf(buf, sizeof buf, "#R %04x %04x",
                 args[0] | (args[1] << 8), args[2] | (args[3] << 8));
        region_sum = 0;
        region_count = 0;
        break;
    case WW_CMD_REGION_END:
        snprintf(buf, sizeof buf, "#E %02x %02x %lu", args[0], region_sum,
                 (unsigned long)region_count);
        break;
    default:
        return;
    }
    emit(buf);
}

void ww_dump_init(ww_emit_fn fn) {
    emit = fn;
    cmd = 0;
    nargs = want_args = 0;
    line[0] = 'D';
    line[1] = ' ';
    line_bytes = 0;
}

bool ww_dump_feed(uint32_t off, uint8_t data) {
    char buf[24];

    switch (off) {
    case WW_MB_CMD:
        cmd = data;
        nargs = 0;
        switch (data) {
        case WW_CMD_BEGIN:      want_args = 1; break;
        case WW_CMD_REGION:     want_args = 4; break;
        case WW_CMD_REGION_END: want_args = 1; break;
        case WW_CMD_FLOW_TIMEOUT:
            want_args = 0;
            flush_data();
            emit("#T");
            break;
        case WW_CMD_DONE:
            want_args = 0;
            flush_data();
            emit("#Z");
            break;
        default:
            want_args = 0;
            flush_data();
            snprintf(buf, sizeof buf, "#? %04lx %02x", (unsigned long)off, data);
            emit(buf);
        }
        return true;

    case WW_MB_ARG:
        if (nargs < want_args) {
            args[nargs++] = data;
            if (nargs == want_args)
                emitf_args();
        } else {
            flush_data();
            snprintf(buf, sizeof buf, "#? %04lx %02x", (unsigned long)off, data);
            emit(buf);
        }
        return true;

    case WW_MB_DATA:
        line[2 + line_bytes * 2] = hex[data >> 4];
        line[3 + line_bytes * 2] = hex[data & 15];
        region_sum += data;
        region_count++;
        if (++line_bytes == LINE_BYTES)
            flush_data();
        return true;

    default:
        return false;
    }
}
