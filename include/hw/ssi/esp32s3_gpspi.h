/*
 * ESP32-S3 GP-SPI (SPI2 / FSPI) master, for the PICSimLab host
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 or
 * (at your option) any later version.
 */
#pragma once

#include "hw/hw.h"
#include "hw/sysbus.h"
#include "hw/ssi/ssi.h"
#include "hw/dma/esp_gdma.h"

#define TYPE_ESP32S3_GPSPI "ssi.esp32s3.gpspi"
#define ESP32S3_GPSPI(obj) OBJECT_CHECK(Esp32s3GpspiState, (obj), TYPE_ESP32S3_GPSPI)

#define ESP32S3_GPSPI_CS_COUNT  3       /* CS0-CS2 reach the host */
#define ESP32S3_GPSPI_REGS      (0x100 / 4)

typedef struct Esp32s3GpspiState {
    SysBusDevice parent_obj;
    MemoryRegion iomem;
    qemu_irq irq;
    qemu_irq cs_gpio[ESP32S3_GPSPI_CS_COUNT];
    SSIBus *spi;
    ESPGdmaState *gdma;         /* set by the machine before realize */
    uint32_t regs[ESP32S3_GPSPI_REGS];
    bool cs_active[ESP32S3_GPSPI_CS_COUNT];
} Esp32s3GpspiState;
