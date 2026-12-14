/*
 * dump_host.c - runs the RP2350's mailbox parser (ww_dump.c) and module
 * editor (ww_module.c) on the host, for tools/test/test_dump.py.
 *
 *   dump_host feed < writes.txt      lines "OFFSET DATA" (hex) -> protocol text
 *   dump_host regions IN OUT SSSS:PPPP...   rewrite the dump module's regions
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ww_dump.h"
#include "ww_module.h"

static void emit(const char *s) { puts(s); }

int main(int argc, char **argv) {
    if (argc >= 2 && strcmp(argv[1], "feed") == 0) {
        unsigned off, data;
        ww_dump_init(emit);
        while (scanf("%x %x", &off, &data) == 2)
            if (!ww_dump_feed(off, (uint8_t)data))
                printf("log mem %05x %02x\n", 0x80000 + off, data);
        return 0;
    }
    if (argc >= 4 && strcmp(argv[1], "regions") == 0) {
        static uint8_t img[0x8000];
        FILE *f = fopen(argv[2], "rb");
        size_t len = fread(img, 1, sizeof img, f);
        fclose(f);
        ww_region_t r[WW_DUMP_MAX_REGIONS];
        unsigned n = 0;
        for (int i = 4; i < argc && n < WW_DUMP_MAX_REGIONS; i++, n++)
            sscanf(argv[i], "%hx:%hx", &r[n].segment, &r[n].paragraphs);
        if (!ww_module_set_regions(img, len, r, n)) {
            fprintf(stderr, "not a dump module\n");
            return 1;
        }
        f = fopen(argv[3], "wb");
        fwrite(img, 1, len, f);
        fclose(f);
        return 0;
    }
    fprintf(stderr, "usage: dump_host feed | regions IN OUT SSSS:PPPP...\n");
    return 2;
}
