#include "pio_scan.h"

#include "board_pins.h"
#include "led-matrix.h"
#include "scan_timing.h"

#include <string.h>

#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "pico/stdlib.h"
#include "pico/time.h"

static int g_dma_chan = -1;
static uint32_t g_pin_mask;
static uint32_t g_blank;

static void matrix_pins_init(void)
{
    g_pin_mask = board_matrix_pin_mask();
    const uint8_t *cols = board_col_pins();
    const uint8_t *rows = board_row_pins();
    for (int i = 0; i < NB_COL; i++) {
        gpio_init(cols[i]);
        gpio_set_dir(cols[i], GPIO_OUT);
        gpio_put(cols[i], 0);
    }
    for (int i = 0; i < NB_ROW; i++) {
        gpio_init(rows[i]);
        gpio_set_dir(rows[i], GPIO_OUT);
        gpio_put(rows[i], 1);
    }
    g_blank = 0;
    for (int i = 0; i < NB_ROW; i++) {
        g_blank |= (1u << rows[i]);
    }
}

static void apply_mask(uint32_t word)
{
    gpio_put_masked(g_pin_mask, word);
}

/* Spin until the 32-bit microsecond clock reaches `target_us`. Returns at once
 * if it already has (a late step is shortened, never shifted). Returns false
 * as soon as abort_check fires, so a new revolution is not kept waiting for
 * the end of the current step. */
static bool wait_until_us(uint32_t target_us, bool (*abort_check)(void))
{
    while (!scan_timing_reached(time_us_32(), target_us)) {
        if (abort_check && abort_check()) {
            return false;
        }
        tight_loop_contents();
    }
    return true;
}

void pio_scan_init(void)
{
    matrix_pins_init();
    apply_mask(g_blank);
    g_dma_chan = dma_claim_unused_channel(true);
}

void pio_scan_blank(void)
{
    apply_mask(g_blank);
}

/** DMA memcpy for scanlist publish (core 0 → core 1 visible buffer). */
void pio_scan_dma_copy(void *dst, const void *src, size_t bytes)
{
    if (g_dma_chan < 0 || bytes == 0) {
        return;
    }
    /* Word-aligned 32-bit transfers. */
    uint32_t count = (uint32_t)((bytes + 3u) / 4u);
    dma_channel_config dc = dma_channel_get_default_config(g_dma_chan);
    channel_config_set_transfer_data_size(&dc, DMA_SIZE_32);
    channel_config_set_read_increment(&dc, true);
    channel_config_set_write_increment(&dc, true);
    dma_channel_configure(g_dma_chan, &dc, dst, src, count, true);
    dma_channel_wait_for_finish_blocking(g_dma_chan);
}

bool pio_scan_run_rev(const VolumeScanlist *list, uint32_t period_us, uint32_t edge_us,
                      bool (*abort_check)(void))
{
    if (list == NULL || period_us == 0) {
        return false;
    }

    const uint32_t count = CODEC_STEPS_PER_REV;
    const uint32_t settle_us = MATRIX_BLANK_SETTLE_US;

    g_pin_mask = list->pin_mask;
    g_blank = list->blank;

    /* Every step is placed against the index edge (scan_timing.h), so neither
     * a late start nor per-step overhead moves the image: a late start skips
     * the steps already past, and overhead only trims a step's lit time. */
    uint32_t i = scan_timing_first_step(edge_us, period_us, count, time_us_32());
    for (; i < count; i++) {
        if (abort_check && abort_check()) {
            apply_mask(g_blank);
            return false;
        }
        uint32_t start = scan_timing_step_start(edge_us, period_us, i, count);
        uint32_t end = scan_timing_step_start(edge_us, period_us, i + 1u, count);
        /* Blank for the settle time at the start of each step, as before, so
         * the previous word cannot ghost into this one. If settle_us is longer
         * than a step (over ~7000 RPM at 48 slices), each word only flashes
         * briefly, late, inside the next step's window. */
        apply_mask(g_blank);
        if (!wait_until_us(start + settle_us, abort_check)) {
            apply_mask(g_blank);
            return false;
        }
        apply_mask(list->steps[i]);
        if (!wait_until_us(end, abort_check)) {
            apply_mask(g_blank);
            return false;
        }
    }

    apply_mask(g_blank);
    return true;
}

void pio_scan_static_frame(const uint32_t row_words[8], uint32_t blank,
                           uint32_t pin_mask, uint16_t dwell_us)
{
    g_pin_mask = pin_mask;
    g_blank = blank;
    for (int r = 0; r < 8; r++) {
        apply_mask(blank);
        busy_wait_us_32(MATRIX_BLANK_SETTLE_US);
        apply_mask(row_words[r]);
        busy_wait_us_32(dwell_us);
    }
    apply_mask(blank);
}
