/*
 * Host-side state shared by the PICSimLab machines (esp32, esp32s3, esp32c3):
 * the chip-select event switch and the ADC waveforms of the host.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 or
 * (at your option) any later version.
 */
#pragma once

#include "qemu/osdep.h"

/* 0: the host asked not to get SPI chip-select events (no SPI slave of its
 * own consumes them). 1 by default, as before the switch existed. */
extern int picsimlab_spi_cs_events;
void qemu_picsimlab_enable_spi_cs_events(int on);

/* A periodic waveform for ADC channel chn: n 12-bit samples over period_ns of
 * guest (virtual) time, linearly interpolated at each conversion. samples is
 * copied. n == 0 or samples == NULL clears it. chn is the channel number of
 * qemu_picsimlab_set_apin on that machine. */
#define PICSIMLAB_APIN_CHANNELS     32
#define PICSIMLAB_APIN_MAX_SAMPLES  65536
void qemu_picsimlab_set_apin_waveform(int chn, const uint16_t *samples, int n,
                                      uint64_t period_ns);

/* The value a conversion of channel chn reads now: the waveform's, when one
 * is set, else dc (the last qemu_picsimlab_set_apin level). */
uint16_t picsimlab_apin_sample(int chn, uint16_t dc);
