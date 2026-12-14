/*
 * ww_module.h - edit an option-module image in RAM: the dump module's region
 * list, and the WW30 checksum (see module8088/wwmod.py for the algorithm).
 * No hardware dependencies.
 */
#ifndef WW_MODULE_H
#define WW_MODULE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WW_DUMP_MAX_REGIONS 12

typedef struct {
    uint16_t segment;
    uint16_t paragraphs;
} ww_region_t;

/* Recompute and store the checksum. Returns false if the image has no valid
 * header or is shorter than the length it claims. */
bool ww_module_fix_checksum(uint8_t *img, size_t len);

/* True if img is the dump module (has the 'WWDP' parameter block). */
bool ww_module_is_dump(const uint8_t *img, size_t len);

/* Replace the dump module's region list and fix the checksum. */
bool ww_module_set_regions(uint8_t *img, size_t len, const ww_region_t *r, unsigned n);

#endif
