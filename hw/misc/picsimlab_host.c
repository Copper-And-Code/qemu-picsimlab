/*
 * Host-side state shared by the PICSimLab machines: see picsimlab_host.h.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 or
 * (at your option) any later version.
 */
#include "qemu/osdep.h"
#include "qemu/timer.h"
#include "hw/misc/picsimlab_host.h"

int picsimlab_spi_cs_events = 1;

void qemu_picsimlab_enable_spi_cs_events(int on)
{
    qatomic_set(&picsimlab_spi_cs_events, on ? 1 : 0);
}

typedef struct {
    uint16_t *samples;
    uint32_t n;
    uint64_t period_ns;
} ApinWave;

/* Set by the host's thread, read by the vCPU in an MMIO read. A static GMutex
 * needs no init. */
static GMutex wave_lock;
static ApinWave waves[PICSIMLAB_APIN_CHANNELS];
static int waves_set;   /* how many channels have one: a cheap fast path */

void qemu_picsimlab_set_apin_waveform(int chn, const uint16_t *samples, int n,
                                      uint64_t period_ns)
{
    uint16_t *copy = NULL, *old;

    if (chn < 0 || chn >= PICSIMLAB_APIN_CHANNELS) {
        return;
    }
    if (samples && n > 0 && period_ns > 0) {
        if (n > PICSIMLAB_APIN_MAX_SAMPLES) {
            n = PICSIMLAB_APIN_MAX_SAMPLES;
        }
        copy = g_new(uint16_t, n);
        for (int i = 0; i < n; i++) {
            copy[i] = samples[i] & 0xfff;
        }
    } else {
        n = 0;
        period_ns = 0;
    }

    g_mutex_lock(&wave_lock);
    old = waves[chn].samples;
    waves_set += (copy != NULL) - (old != NULL);
    waves[chn].samples = copy;
    waves[chn].n = n;
    waves[chn].period_ns = period_ns;
    g_mutex_unlock(&wave_lock);
    g_free(old);
}

uint16_t picsimlab_apin_sample(int chn, uint16_t dc)
{
    uint16_t v = dc;

    if (!qatomic_read(&waves_set) || chn < 0 || chn >= PICSIMLAB_APIN_CHANNELS) {
        return dc;
    }
    g_mutex_lock(&wave_lock);
    const ApinWave *w = &waves[chn];
    if (w->samples) {
        uint64_t t = (uint64_t)qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) % w->period_ns;
        /* position in samples, 16.16 fixed point */
        unsigned __int128 pos = ((unsigned __int128)t * w->n << 16) / w->period_ns;
        uint32_t i = (uint32_t)(pos >> 16) % w->n;
        uint32_t frac = (uint32_t)pos & 0xffff;
        int32_t a = w->samples[i];
        int32_t b = w->samples[(i + 1) % w->n];
        v = (uint16_t)(a + (((b - a) * (int32_t)frac) >> 16));
    }
    g_mutex_unlock(&wave_lock);
    return v;
}
