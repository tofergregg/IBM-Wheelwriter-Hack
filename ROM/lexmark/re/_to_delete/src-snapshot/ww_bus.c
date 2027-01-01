/*
 * ww_bus.c - 8088 option-bus interface (PIO + DMA). See ww_bus.pio for the
 * state machines and the timing budget.
 *
 * Data path for a read of the ROM window or a claimed I/O port:
 *
 *   ww_lookup (PIO2 SM0) --RX FIFO--> DMA "addr" channel
 *       copies the pointer into the "data" channel's READ_ADDR trigger
 *   DMA "data" channel --> ww_drive (PIO0 SM0) TX FIFO
 *       copies one 16-bit table entry
 *   ww_drive decides, and if it is a read of ours, drives AD0-7 with help
 *   from ww_xcvr (PIO1 SM0), which owns the transceiver's DIR pin.
 *
 * Writes to the upper half of memory and to I/O space go
 *   ww_write (PIO2 SM1) --RX FIFO--> DMA "ring" channel --> write_ring[]
 */
#include "ww_bus.h"
#include "ww_pins.h"
#include "ww_bus.pio.h"

#include <stdio.h>

#include "pico/time.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "hardware/structs/busctrl.h"
#include "hardware/sync.h"

#define DRIVE_PIO   pio0
#define DRIVE_SM    0u
#define XCVR_PIO    pio1
#define XCVR_SM     0u
#define LOOKUP_PIO  pio2
#define LOOKUP_SM   0u
#define WRITE_SM    1u          /* also on PIO2 */

#define ENTRY_OURS  0x100u      /* table entry bit 8: answer this read */

/* Lookup tables, one 16-bit entry per A0-A14 value. Each must be 64 KB
 * aligned because ww_lookup forms the address as (base_high16 << 16) |
 * (A0-A14 << 1). */
static uint16_t rom_table[WW_ROM_WINDOW_SIZE] __attribute__((aligned(65536)));
static uint16_t port_table[WW_ROM_WINDOW_SIZE] __attribute__((aligned(65536)));

/* Captured writes. The DMA ring wraps on the write address, so the buffer
 * must be aligned to its own size (a power of two, at most 32 KB). */
#define RING_BYTES     (WW_WRITE_RING_ENTRIES * 4u)
#define RING_SIZE_BITS 15       /* log2(RING_BYTES); 15 is the DMA maximum */
_Static_assert(RING_BYTES == (1u << RING_SIZE_BITS), "ring size mismatch");
static uint32_t write_ring[WW_WRITE_RING_ENTRIES] __attribute__((aligned(RING_BYTES)));
static uint32_t ring_read_index;

static int dma_addr_ch = -1, dma_data_ch = -1, dma_ring_ch = -1;

/* Kept so ww_bus_resync() can put every state machine back to its start. */
static pio_sm_config cfg_drive, cfg_xcvr, cfg_lookup, cfg_write;
static uint off_xcvr, off_lookup, off_write;

/* RP2350 DMA: a transfer count with MODE=0xF in bits 31:28 never ends. */
/* Endless mode (top 4 bits = 0xF). The count bits must not be 0: with a
 * count of 0 the channel completes as soon as it is triggered, which left
 * both PIO2 channels idle at bring-up. The SDK's own
 * dma_encode_endless_transfer_count() returns 0xffffffff for this reason. */
#define DMA_ENDLESS 0xffffffffu

/* Load a value into a stopped state machine's X or Y register. */
static void sm_set_scratch(PIO pio, uint sm, enum pio_src_dest reg, uint32_t value) {
    pio_sm_put_blocking(pio, sm, value);
    pio_sm_exec(pio, sm, pio_encode_pull(false, true));
    pio_sm_exec(pio, sm, pio_encode_mov(reg, pio_osr));
}

static void init_pins(void) {
    /* Every bus signal arrives through a buffer, so no pulls. gpio_init
     * also clears the RP2350 pad isolation latch. */
    for (uint pin = 0; pin < WW_BUS_PIN_COUNT; pin++) {
        gpio_init(pin);
        gpio_set_dir(pin, GPIO_IN);
        gpio_disable_pulls(pin);
    }
    gpio_init(WW_PIN_BUSCLK);
    gpio_set_dir(WW_PIN_BUSCLK, GPIO_IN);
    gpio_disable_pulls(WW_PIN_BUSCLK);

    /* Keep the data transceiver disabled until everything is running. The
     * board's 10k pull-up already holds it off; drive it high to be sure. */
    gpio_init(WW_PIN_XCVR_OE_N);
    gpio_put(WW_PIN_XCVR_OE_N, 1);
    gpio_set_dir(WW_PIN_XCVR_OE_N, GPIO_OUT);
}

static bool init_drive_sm(void) {
    /* ww_drive uses "out pc", so it must sit at offset 0 of PIO0. */
    if (!pio_can_add_program_at_offset(DRIVE_PIO, &ww_drive_program, 0))
        return false;
    pio_add_program_at_offset(DRIVE_PIO, &ww_drive_program, 0);

    pio_sm_config c = ww_drive_program_get_default_config(0);
    sm_config_set_in_pin_base(&c, WW_PIN_AD0);          /* mov osr, pins */
    sm_config_set_out_pins(&c, WW_PIN_AD0, 8);          /* AD0-7 */
    sm_config_set_jmp_pin(&c, WW_PIN_WR_N);
    sm_config_set_out_shift(&c, true, false, 32);       /* right, no autopull */
    sm_config_set_clkdiv(&c, 1.0f);

    /* AD0-7 start as inputs with a 0 latched, then hand them to PIO0. */
    pio_sm_set_pins_with_mask(DRIVE_PIO, DRIVE_SM, 0, 0xffu);
    pio_sm_set_pindirs_with_mask(DRIVE_PIO, DRIVE_SM, 0, 0xffu);
    for (uint pin = WW_PIN_AD0; pin < WW_PIN_AD0 + 8; pin++)
        pio_gpio_init(DRIVE_PIO, pin);

    cfg_drive = c;
    return pio_sm_init(DRIVE_PIO, DRIVE_SM, ww_drive_wrap_target, &c) == PICO_OK;
}

static bool init_xcvr_sm(void) {
#ifdef WW_LISTEN_ONLY
    /* Listen-only: hold DIR high as a plain output; PIO1 never owns it. */
    gpio_init(WW_PIN_XCVR_DIR);
    gpio_put(WW_PIN_XCVR_DIR, 1);
    gpio_set_dir(WW_PIN_XCVR_DIR, GPIO_OUT);
    return true;
#endif
    /* GPIO40 is only reachable from a PIO whose GPIO base is 16. */
    if (pio_set_gpio_base(XCVR_PIO, 16) != PICO_OK)
        return false;
    if (!pio_can_add_program(XCVR_PIO, &ww_xcvr_program))
        return false;
    uint offset = pio_add_program(XCVR_PIO, &ww_xcvr_program);
    off_xcvr = offset;

    pio_sm_config c = ww_xcvr_program_get_default_config(offset);
    sm_config_set_set_pins(&c, WW_PIN_XCVR_DIR, 1);
    sm_config_set_clkdiv(&c, 1.0f);
    cfg_xcvr = c;
    if (pio_sm_init(XCVR_PIO, XCVR_SM, offset, &c) != PICO_OK)
        return false;

    /* DIR high (listen) before PIO1 takes the pin; the board pull-up holds
     * it high until then. */
    const uint64_t dir_mask = 1ull << WW_PIN_XCVR_DIR;
    pio_sm_set_pins_with_mask64(XCVR_PIO, XCVR_SM, dir_mask, dir_mask);
    pio_sm_set_pindirs_with_mask64(XCVR_PIO, XCVR_SM, dir_mask, dir_mask);
    pio_gpio_init(XCVR_PIO, WW_PIN_XCVR_DIR);
    return true;
}

static bool init_lookup_and_write_sms(void) {
    if (!pio_can_add_program(LOOKUP_PIO, &ww_lookup_program))
        return false;
    off_lookup = pio_add_program(LOOKUP_PIO, &ww_lookup_program);
    if (!pio_can_add_program(LOOKUP_PIO, &ww_write_program))
        return false;
    off_write = pio_add_program(LOOKUP_PIO, &ww_write_program);

    pio_sm_config c = ww_lookup_program_get_default_config(off_lookup);
    sm_config_set_in_pin_base(&c, WW_PIN_AD0);
    sm_config_set_jmp_pin(&c, WW_PIN_IO_M);
    sm_config_set_in_shift(&c, true, false, 32);        /* right, no autopush */
    sm_config_set_clkdiv(&c, 1.0f);
    cfg_lookup = c;
    if (pio_sm_init(LOOKUP_PIO, LOOKUP_SM, off_lookup + ww_lookup_wrap_target, &c) != PICO_OK)
        return false;
    sm_set_scratch(LOOKUP_PIO, LOOKUP_SM, pio_x, (uint32_t)rom_table >> 16);
    sm_set_scratch(LOOKUP_PIO, LOOKUP_SM, pio_y, (uint32_t)port_table >> 16);

    c = ww_write_program_get_default_config(off_write);
    sm_config_set_in_pin_base(&c, WW_PIN_AD0);
    sm_config_set_jmp_pin(&c, WW_PIN_WR_N);
    sm_config_set_in_shift(&c, false, false, 32);       /* LEFT, no autopush */
    sm_config_set_out_shift(&c, true, false, 32);
    sm_config_set_clkdiv(&c, 1.0f);
    cfg_write = c;
    return pio_sm_init(LOOKUP_PIO, WRITE_SM, off_write + ww_write_wrap_target, &c) == PICO_OK;
}

static void init_dma(void) {
    dma_addr_ch = dma_claim_unused_channel(true);
    dma_data_ch = dma_claim_unused_channel(true);
    dma_ring_ch = dma_claim_unused_channel(true);

    /* Data channel: one 16-bit table entry into ww_drive's TX FIFO. A 16-bit
     * write is replicated across both halves of the 32-bit FIFO word, which
     * is fine: ww_drive only looks at bits 8:0. Started by writes to its
     * READ_ADDR trigger alias; the count of 1 reloads on every trigger. */
    dma_channel_config d = dma_channel_get_default_config(dma_data_ch);
    channel_config_set_transfer_data_size(&d, DMA_SIZE_16);
    channel_config_set_read_increment(&d, false);
    channel_config_set_write_increment(&d, false);
    channel_config_set_dreq(&d, pio_get_dreq(DRIVE_PIO, DRIVE_SM, true));
    channel_config_set_high_priority(&d, true);
    dma_channel_configure(dma_data_ch, &d, &DRIVE_PIO->txf[DRIVE_SM], rom_table, 1, false);

    /* Address channel: forever copy pointers from ww_lookup into the data
     * channel's READ_ADDR trigger. */
    dma_channel_config a = dma_channel_get_default_config(dma_addr_ch);
    channel_config_set_transfer_data_size(&a, DMA_SIZE_32);
    channel_config_set_read_increment(&a, false);
    channel_config_set_write_increment(&a, false);
    channel_config_set_dreq(&a, pio_get_dreq(LOOKUP_PIO, LOOKUP_SM, false));
    channel_config_set_high_priority(&a, true);
    dma_channel_configure(dma_addr_ch, &a, &dma_hw->ch[dma_data_ch].al3_read_addr_trig,
                          &LOOKUP_PIO->rxf[LOOKUP_SM], DMA_ENDLESS, true);

    /* Ring channel: captured writes into write_ring[], wrapping forever. */
    dma_channel_config r = dma_channel_get_default_config(dma_ring_ch);
    channel_config_set_transfer_data_size(&r, DMA_SIZE_32);
    channel_config_set_read_increment(&r, false);
    channel_config_set_write_increment(&r, true);
    channel_config_set_ring(&r, true, RING_SIZE_BITS);
    channel_config_set_dreq(&r, pio_get_dreq(LOOKUP_PIO, WRITE_SM, false));
    dma_channel_configure(dma_ring_ch, &r, write_ring, &LOOKUP_PIO->rxf[WRITE_SM],
                          DMA_ENDLESS, true);

    /* Let DMA win bus arbitration so CPU activity cannot delay a lookup. */
    busctrl_hw->priority = BUSCTRL_BUS_PRIORITY_DMA_W_BITS | BUSCTRL_BUS_PRIORITY_DMA_R_BITS;
}

bool ww_bus_init(void) {
    /* Window reads 0xFF until an image is loaded; no ports claimed. */
    ww_bus_load_rom(NULL, 0);
    for (size_t i = 0; i < WW_ROM_WINDOW_SIZE; i++)
        port_table[i] = 0;

    init_pins();
    if (!init_drive_sm() || !init_xcvr_sm() || !init_lookup_and_write_sms())
        return false;
    init_dma();

    /* Start all four state machines on the same clock cycle so ww_lookup and
     * ww_drive see the same first bus cycle and stay in step: PIO1 is the
     * "this" block, PIO0 its previous neighbour and PIO2 its next. */
#ifdef WW_LISTEN_ONLY
    /* Listen-only build: leave ww_drive and ww_xcvr stopped, so DIR stays
     * high (bus -> Pico) and AD0-7 are never driven. The lookup chain stalls
     * harmlessly once ww_drive's FIFO is full; write capture still runs. */
    pio_enable_sm_multi_mask_in_sync(XCVR_PIO, 0u, 0u,
                                     (1u << LOOKUP_SM) | (1u << WRITE_SM));
#else
    pio_enable_sm_multi_mask_in_sync(XCVR_PIO,
                                     1u << DRIVE_SM,
                                     1u << XCVR_SM,
                                     (1u << LOOKUP_SM) | (1u << WRITE_SM));
#endif

    /* Transceiver on, pointing bus -> Pico (DIR is high). */
    gpio_put(WW_PIN_XCVR_OE_N, 0);
    return true;
}

void ww_bus_load_rom(const uint8_t *image, size_t len) {
    for (size_t i = 0; i < WW_ROM_WINDOW_SIZE; i++)
        rom_table[i] = ENTRY_OURS | (image && i < len ? image[i] : 0xffu);
}

void ww_bus_poke_rom(uint32_t offset, uint8_t value) {
    if (offset < WW_ROM_WINDOW_SIZE)
        rom_table[offset] = ENTRY_OURS | value;
}

void ww_bus_set_port(uint16_t port, uint8_t value) {
    /* ww_drive already checked A15 = 0; the table covers A0-A14. */
    if (port < WW_ROM_WINDOW_SIZE)
        port_table[port] = ENTRY_OURS | value;
}

void ww_bus_release_port(uint16_t port) {
    if (port < WW_ROM_WINDOW_SIZE)
        port_table[port] = 0;
}

static uint32_t ring_write_index(void) {
    return (((uint32_t)dma_hw->ch[dma_ring_ch].write_addr - (uint32_t)write_ring) / 4u)
           % WW_WRITE_RING_ENTRIES;
}

uint32_t ww_bus_write_backlog(void) {
    return (ring_write_index() - ring_read_index) % WW_WRITE_RING_ENTRIES;
}

bool ww_bus_get_write(ww_write_t *w) {
    if (ring_read_index == ring_write_index())
        return false;

    uint32_t word = write_ring[ring_read_index];
    ring_read_index = (ring_read_index + 1u) % WW_WRITE_RING_ENTRIES;

    w->data = word & 0xffu;
    w->addr = (word >> 8) & 0xfffffu;
    w->io = (word >> 29) & 1u;
    if (w->io)
        w->addr &= 0xffffu;
    return true;
}

void ww_bus_print_diag(void) {
    unsigned ale = 0, iom = 0, wr = 0;
    uint32_t prev = gpio_get_all();
    absolute_time_t end = make_timeout_time_us(1000);
    while (!time_reached(end)) {
        uint32_t now = gpio_get_all();
        uint32_t rose = now & ~prev;
        ale += (rose >> WW_PIN_ALE) & 1u;
        iom += (rose >> WW_PIN_IO_M) & 1u;
        wr  += (rose >> WW_PIN_WR_N) & 1u;
        prev = now;
    }
    printf("#X pc lookup=%u write=%u drive=%u | ring=%lu rx_write=%u | "
           "pins=%06lx | 1ms rises ale=%u iom=%u wr=%u\n",
           (unsigned)pio_sm_get_pc(LOOKUP_PIO, LOOKUP_SM),
           (unsigned)pio_sm_get_pc(LOOKUP_PIO, WRITE_SM),
           (unsigned)pio_sm_get_pc(DRIVE_PIO, DRIVE_SM),
           (unsigned long)ring_write_index(),
           (unsigned)pio_sm_get_rx_fifo_level(LOOKUP_PIO, WRITE_SM),
           (unsigned long)(prev & 0x7fffffu), ale, iom, wr);
    const int chans[3] = {dma_addr_ch, dma_data_ch, dma_ring_ch};
    const char *names[3] = {"addr", "data", "ring"};
    for (int i = 0; i < 3; i++) {
        dma_channel_hw_t *ch = &dma_hw->ch[chans[i]];
        printf("#X dma %s ch=%d ctrl=%08lx count=%08lx read=%08lx write=%08lx\n",
               names[i], chans[i], (unsigned long)ch->ctrl_trig,
               (unsigned long)ch->transfer_count, (unsigned long)ch->read_addr,
               (unsigned long)ch->write_addr);
    }
}

static uint32_t reads_answered;

uint32_t ww_bus_reads_answered(void) {
    while (!pio_sm_is_rx_fifo_empty(XCVR_PIO, XCVR_SM)) {
        (void)pio_sm_get(XCVR_PIO, XCVR_SM);
        reads_answered++;
    }
    return reads_answered;
}

uint32_t ww_bus_ring_head(void) {
    return ring_write_index();
}

bool ww_bus_ring_peek(uint32_t *idx, ww_write_t *w) {
    if (*idx == ring_write_index())
        return false;
    uint32_t word = write_ring[*idx];
    *idx = (*idx + 1u) % WW_WRITE_RING_ENTRIES;
    w->data = word & 0xffu;
    w->addr = (word >> 8) & 0xfffffu;
    w->io = (word >> 29) & 1u;
    if (w->io)
        w->addr &= 0xffffu;
    return true;
}

/* Put the bus state machines back in step.
 *
 * ww_lookup (which fetches the table entry for each bus cycle) and ww_drive
 * (which consumes one entry per cycle) only agree while they count the same
 * ALE pulses. While the typewriter is off its bus lines float, and noise on
 * ALE can make them count differently; from then on ww_drive answers every
 * read with the entry for a different cycle. A logic-analyzer probe on ALE
 * hides this by holding the line at a defined level. Restarting all four
 * state machines on the same clock cycle, with empty FIFOs, fixes it. */
void ww_bus_resync(void) {
#ifndef WW_LISTEN_ONLY
    gpio_put(WW_PIN_XCVR_OE_N, 1);              /* transceiver off meanwhile */
#endif
    uint32_t irqs = save_and_disable_interrupts();
    pio_sm_set_enabled(DRIVE_PIO, DRIVE_SM, false);
    pio_sm_set_enabled(LOOKUP_PIO, LOOKUP_SM, false);
    pio_sm_set_enabled(LOOKUP_PIO, WRITE_SM, false);
#ifndef WW_LISTEN_ONLY
    pio_sm_set_enabled(XCVR_PIO, XCVR_SM, false);
#endif
    dma_channel_abort(dma_addr_ch);
    dma_channel_abort(dma_data_ch);

    /* AD0-7 back to inputs, DIR back to listen, no handshake pending. */
    pio_sm_set_pindirs_with_mask(DRIVE_PIO, DRIVE_SM, 0, 0xffu);
#ifndef WW_LISTEN_ONLY
    const uint64_t dir_mask = 1ull << WW_PIN_XCVR_DIR;
    pio_sm_set_pins_with_mask64(XCVR_PIO, XCVR_SM, dir_mask, dir_mask);
#endif
    pio_interrupt_clear(XCVR_PIO, IRQ_DRIVE_REQ);
    pio_interrupt_clear(XCVR_PIO, IRQ_RELEASE);
    pio_interrupt_clear(DRIVE_PIO, IRQ_DRIVE_ACK);

    /* pio_sm_init: disable, clear FIFOs, restart, jump to the start. */
    pio_sm_init(DRIVE_PIO, DRIVE_SM, ww_drive_wrap_target, &cfg_drive);
    pio_sm_init(LOOKUP_PIO, LOOKUP_SM, off_lookup + ww_lookup_wrap_target, &cfg_lookup);
    sm_set_scratch(LOOKUP_PIO, LOOKUP_SM, pio_x, (uint32_t)rom_table >> 16);
    sm_set_scratch(LOOKUP_PIO, LOOKUP_SM, pio_y, (uint32_t)port_table >> 16);
    pio_sm_init(LOOKUP_PIO, WRITE_SM, off_write + ww_write_wrap_target, &cfg_write);
#ifndef WW_LISTEN_ONLY
    pio_sm_init(XCVR_PIO, XCVR_SM, off_xcvr + ww_xcvr_wrap_target, &cfg_xcvr);
#endif

    /* Re-arm the address channel (endless), then start everything together. */
    dma_channel_set_trans_count(dma_addr_ch, DMA_ENDLESS, false);
    dma_channel_start(dma_addr_ch);
#ifdef WW_LISTEN_ONLY
    pio_enable_sm_multi_mask_in_sync(XCVR_PIO, 0u, 0u, (1u << LOOKUP_SM) | (1u << WRITE_SM));
#else
    pio_enable_sm_multi_mask_in_sync(XCVR_PIO, 1u << DRIVE_SM, 1u << XCVR_SM,
                                     (1u << LOOKUP_SM) | (1u << WRITE_SM));
#endif
    restore_interrupts(irqs);
#ifndef WW_LISTEN_ONLY
    gpio_put(WW_PIN_XCVR_OE_N, 0);
#endif
}

/* Entries waiting in ww_drive's TX FIFO. In step this stays at 0 or 1; stuck
 * at 4 (full) means ww_lookup has got ahead. */
uint32_t ww_bus_drive_backlog(void) {
    return pio_sm_get_tx_fifo_level(DRIVE_PIO, DRIVE_SM);
}
