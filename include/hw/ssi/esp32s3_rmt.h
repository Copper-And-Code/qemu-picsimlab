/*
 * ESP32-S3 RMT controller, transmit side (PICSimLab host)
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 or
 * (at your option) any later version.
 */
#pragma once

#include "hw/hw.h"
#include "hw/sysbus.h"
#include "qemu/timer.h"

#define TYPE_ESP32S3_RMT "ssi.esp32s3.rmt"
#define ESP32S3_RMT(obj) OBJECT_CHECK(Esp32s3RmtState, (obj), TYPE_ESP32S3_RMT)

#define ESP32S3_RMT_CHANNELS     8      /* 0-3 transmit, 4-7 receive */
#define ESP32S3_RMT_TX_CHANNELS  4
#define ESP32S3_RMT_CH_WORDS     48     /* SOC_RMT_MEM_WORDS_PER_CHANNEL */
#define ESP32S3_RMT_MEM_WORDS    (ESP32S3_RMT_CHANNELS * ESP32S3_RMT_CH_WORDS)
#define ESP32S3_RMT_MEM_OFFSET   0x800  /* RMTMEM, 0x60016800 */

typedef struct Esp32s3RmtState {
    SysBusDevice parent_obj;
    MemoryRegion iomem;
    qemu_irq irq;
    QEMUTimer timer;

    uint32_t tx_conf0[ESP32S3_RMT_TX_CHANNELS];
    uint32_t rx_conf[ESP32S3_RMT_TX_CHANNELS][2];
    uint32_t carrier[ESP32S3_RMT_CHANNELS];
    uint32_t tx_lim[ESP32S3_RMT_TX_CHANNELS];
    uint32_t rx_lim[ESP32S3_RMT_TX_CHANNELS];
    uint32_t int_raw;
    uint32_t int_ena;
    uint32_t sys_conf;
    uint32_t tx_sim;
    uint32_t mem[ESP32S3_RMT_MEM_WORDS];

    /* transmit state, per TX channel */
    bool running[ESP32S3_RMT_TX_CHANNELS];
    uint32_t rd_ptr[ESP32S3_RMT_TX_CHANNELS];   /* items read, from the start */
    uint32_t since_thr[ESP32S3_RMT_TX_CHANNELS];
    uint32_t apb_wr[ESP32S3_RMT_CHANNELS];      /* FIFO (CHnDATA) write pointer */
} Esp32s3RmtState;
