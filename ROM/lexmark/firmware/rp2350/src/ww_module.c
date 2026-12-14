/*
 * ww_module.c - see ww_module.h.
 */
#include "ww_module.h"

#include <string.h>

#define PARAMS_OFFSET 0xC0u     /* matches module8088/dump.asm */

static unsigned module_paras(const uint8_t *img, size_t len) {
    if (len < 16 || img[0] != 0x55 || img[1] != 0xAA)
        return 0;
    unsigned paras = img[4] | (img[5] << 8);
    if (paras < 2 || (size_t)paras * 16 > len)
        return 0;
    return paras;
}

bool ww_module_fix_checksum(uint8_t *img, size_t len) {
    unsigned paras = module_paras(img, len);
    if (!paras)
        return false;
    uint8_t sum = img[1] + img[2] + img[4] + img[8];
    for (unsigned p = 1; p <= paras - 1; p <<= 1)
        sum += img[p * 16];
    img[(paras - 1) * 16 + 14] = sum;
    return true;
}

bool ww_module_is_dump(const uint8_t *img, size_t len) {
    return module_paras(img, len) && len > PARAMS_OFFSET + 6 + WW_DUMP_MAX_REGIONS * 4 &&
           memcmp(img + PARAMS_OFFSET, "WWDP", 4) == 0;
}

bool ww_module_set_regions(uint8_t *img, size_t len, const ww_region_t *r, unsigned n) {
    if (!ww_module_is_dump(img, len) || n > WW_DUMP_MAX_REGIONS)
        return false;
    uint8_t *p = img + PARAMS_OFFSET + 4;
    p[0] = (uint8_t)n;
    p += 2;
    for (unsigned i = 0; i < WW_DUMP_MAX_REGIONS; i++, p += 4) {
        uint16_t s = i < n ? r[i].segment : 0, c = i < n ? r[i].paragraphs : 0;
        p[0] = s & 0xff;
        p[1] = s >> 8;
        p[2] = c & 0xff;
        p[3] = c >> 8;
    }
    return ww_module_fix_checksum(img, len);
}
