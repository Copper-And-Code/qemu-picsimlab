/*
 * ESP32-S3 GP-SPI (SPI2 / FSPI) master, for the PICSimLab host
 *
 * The register map of components/soc/esp32s3/include/soc/spi_reg.h, master
 * user mode only: a write of CMD.USR runs the whole transaction at once,
 * phase by phase (command, address, MOSI / MISO data; dummy cycles clock no
 * byte), through the SSI bus, where the machine puts a picsimlab_spi shim
 * that hands every byte to the host. The data comes from and goes to W0-W15
 * (W8 on with the *_HIGHPART bits), or the GDMA channel bound to SPI2 when
 * DMA_CONF.DMA_TX_ENA / DMA_RX_ENA are set (IDF's spi_master always uses
 * DMA when the bus has a channel, as MicroPython's machine.SPI does).
 * TRANS_DONE is raised at the end; CS0-CS2 that MISC does not disable are
 * driven low for the transaction and released after it unless
 * CS_KEEP_ACTIVE.
 *
 * The command and the address are sent in the byte order IDF leaves in the
 * registers (HAL_SPI_SWAP_DATA_TX: the most significant byte first in the
 * low byte), low byte first.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 or
 * (at your option) any later version.
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "qapi/error.h"
#include "hw/sysbus.h"
#include "hw/irq.h"
#include "hw/qdev-properties.h"
#include "hw/ssi/ssi.h"
#include "hw/ssi/esp32s3_gpspi.h"

#define R(off)          ((off) / 4)
#define A_CMD           0x00
#define A_ADDR          0x04
#define A_USER          0x10
#define A_USER1         0x14
#define A_USER2         0x18
#define A_MS_DLEN       0x1C
#define A_MISC          0x20
#define A_DMA_CONF      0x30
#define A_DMA_INT_ENA   0x34
#define A_DMA_INT_CLR   0x38
#define A_DMA_INT_RAW   0x3C
#define A_DMA_INT_ST    0x40
#define A_DMA_INT_SET   0x44
#define A_W0            0x98
#define A_DATE          0xF0

#define CMD_USR             (1u << 24)
#define CMD_UPDATE          (1u << 23)

#define USER_COMMAND        (1u << 31)
#define USER_ADDR           (1u << 30)
#define USER_MISO           (1u << 28)
#define USER_MOSI           (1u << 27)
#define USER_MOSI_HIGHPART  (1u << 25)
#define USER_MISO_HIGHPART  (1u << 24)

#define MISC_CS_KEEP_ACTIVE (1u << 30)

#define DMA_TX_ENA          (1u << 28)
#define DMA_RX_ENA          (1u << 27)

#define INT_TRANS_DONE      (1u << 12)

#define BUF_BYTES           64      /* W0-W15 */

static int gpspi_dbg = -1;
#define DBG(...) do { \
        if (gpspi_dbg < 0) { gpspi_dbg = getenv("S3_SPIDBG") != NULL; } \
        if (gpspi_dbg) { fprintf(stderr, "gpspi: " __VA_ARGS__); } \
    } while (0)

static void update_irq(Esp32s3GpspiState *s)
{
    qemu_set_irq(s->irq, (s->regs[R(A_DMA_INT_RAW)] & s->regs[R(A_DMA_INT_ENA)]) != 0);
}

static void set_cs(Esp32s3GpspiState *s, int i, bool active)
{
    if (s->cs_active[i] != active) {
        s->cs_active[i] = active;
        qemu_set_irq(s->cs_gpio[i], active ? 0 : 1);
    }
}

static uint8_t *wbuf(Esp32s3GpspiState *s)
{
    return (uint8_t *) &s->regs[R(A_W0)];
}

static void send_phase(Esp32s3GpspiState *s, uint32_t value, uint32_t bits)
{
    for (uint32_t i = 0; i < (bits + 7) / 8 && i < 4; i++) {
        ssi_transfer(s->spi, (value >> (8 * i)) & 0xFF);
    }
}

static void run_transaction(Esp32s3GpspiState *s)
{
    uint32_t user = s->regs[R(A_USER)];
    uint32_t misc = s->regs[R(A_MISC)];
    uint32_t dma = s->regs[R(A_DMA_CONF)];
    uint32_t bits = (s->regs[R(A_MS_DLEN)] & 0x3FFFF) + 1;
    uint32_t n = (bits + 7) / 8;
    bool mosi = user & USER_MOSI;
    bool miso = user & USER_MISO;
    bool tx_dma = mosi && (dma & DMA_TX_ENA) && s->gdma;
    bool rx_dma = miso && (dma & DMA_RX_ENA) && s->gdma;
    uint8_t *tx = NULL, *rx = NULL;

    for (int i = 0; i < ESP32S3_GPSPI_CS_COUNT; i++) {
        if (!(misc & (1u << i))) {
            set_cs(s, i, true);
        }
    }

    if (user & USER_COMMAND) {
        uint32_t user2 = s->regs[R(A_USER2)];
        send_phase(s, user2 & 0xFFFF, ((user2 >> 28) & 0xF) + 1);
    }
    if (user & USER_ADDR) {
        send_phase(s, s->regs[R(A_ADDR)], ((s->regs[R(A_USER1)] >> 27) & 0x1F) + 1);
    }

    if (mosi || miso) {
        tx = g_malloc0(n);
        rx = g_malloc0(n);
        if (tx_dma) {
            uint32_t chan;
            if (!esp_gdma_get_channel_periph(s->gdma, GDMA_SPI2, ESP_GDMA_OUT_IDX, &chan) ||
                !esp_gdma_read_channel(s->gdma, chan, tx, n)) {
                qemu_log_mask(LOG_GUEST_ERROR, "esp32s3.gpspi: no TX DMA for %u bytes\n", n);
            }
        } else if (mosi) {
            uint32_t off = (user & USER_MOSI_HIGHPART) ? 32 : 0;
            for (uint32_t i = 0; i < n; i++) {
                tx[i] = wbuf(s)[(off + i) % BUF_BYTES];
            }
        } else {
            memset(tx, 0xFF, n);   /* a read: MOSI idles high */
        }
        for (uint32_t i = 0; i < n; i++) {
            rx[i] = ssi_transfer(s->spi, tx[i]);
        }
        DBG("%u bytes, mosi %d%s miso %d%s, first %02x/%02x\n", n, mosi, tx_dma ? " dma" : "",
            miso, rx_dma ? " dma" : "", tx[0], rx[0]);
        if (rx_dma) {
            uint32_t chan;
            if (!esp_gdma_get_channel_periph(s->gdma, GDMA_SPI2, ESP_GDMA_IN_IDX, &chan) ||
                !esp_gdma_write_channel(s->gdma, chan, rx, n)) {
                qemu_log_mask(LOG_GUEST_ERROR, "esp32s3.gpspi: no RX DMA for %u bytes\n", n);
            }
        } else if (miso) {
            uint32_t off = (user & USER_MISO_HIGHPART) ? 32 : 0;
            for (uint32_t i = 0; i < n; i++) {
                wbuf(s)[(off + i) % BUF_BYTES] = rx[i];
            }
        }
        g_free(tx);
        g_free(rx);
    }

    if (!(misc & MISC_CS_KEEP_ACTIVE)) {
        for (int i = 0; i < ESP32S3_GPSPI_CS_COUNT; i++) {
            set_cs(s, i, false);
        }
    }
    s->regs[R(A_CMD)] &= ~CMD_USR;
    s->regs[R(A_DMA_INT_RAW)] |= INT_TRANS_DONE;
    update_irq(s);
}

static uint64_t esp32s3_gpspi_read_reg(Esp32s3GpspiState *s, hwaddr addr);

static uint64_t esp32s3_gpspi_read(void *opaque, hwaddr addr, unsigned int size)
{
    Esp32s3GpspiState *s = ESP32S3_GPSPI(opaque);
    uint64_t r = esp32s3_gpspi_read_reg(s, addr);
    DBG("R %02x = %08x\n", (unsigned) addr, (unsigned) r);
    return r;
}

static uint64_t esp32s3_gpspi_read_reg(Esp32s3GpspiState *s, hwaddr addr)
{

    switch (addr) {
    case A_DMA_INT_ST:
        return s->regs[R(A_DMA_INT_RAW)] & s->regs[R(A_DMA_INT_ENA)];
    case A_DMA_INT_CLR:
    case A_DMA_INT_SET:
        return 0;
    case A_DATE:
        return 0x2101190;
    }
    if (addr < sizeof(s->regs)) {
        return s->regs[R(addr)];
    }
    return 0;
}

static void esp32s3_gpspi_write(void *opaque, hwaddr addr, uint64_t value, unsigned int size)
{
    Esp32s3GpspiState *s = ESP32S3_GPSPI(opaque);

    DBG("W %02x = %08x\n", (unsigned) addr, (unsigned) value);
    switch (addr) {
    case A_CMD:
        /* UPDATE (copy the configuration to the SPI clock domain) is done at
         * once; IDF waits for it to read back clear. */
        s->regs[R(A_CMD)] = value & ~CMD_UPDATE;
        if (value & CMD_USR) {
            run_transaction(s);
        }
        return;
    case A_DMA_INT_CLR:
        s->regs[R(A_DMA_INT_RAW)] &= ~value;
        update_irq(s);
        return;
    case A_DMA_INT_SET:
        s->regs[R(A_DMA_INT_RAW)] |= value;
        update_irq(s);
        return;
    case A_DMA_INT_ENA:
        s->regs[R(A_DMA_INT_ENA)] = value;
        update_irq(s);
        return;
    case A_DMA_INT_RAW:
    case A_DMA_INT_ST:
    case A_DATE:
        return;
    case A_MISC: {
        s->regs[R(A_MISC)] = value;
        /* releasing CS_KEEP_ACTIVE (or disabling a CS) ends a kept select */
        for (int i = 0; i < ESP32S3_GPSPI_CS_COUNT; i++) {
            if (!(value & MISC_CS_KEEP_ACTIVE) || (value & (1u << i))) {
                set_cs(s, i, false);
            }
        }
        return;
    }
    }
    if (addr < sizeof(s->regs)) {
        s->regs[R(addr)] = value;
    }
}

static const MemoryRegionOps esp32s3_gpspi_ops = {
    .read = esp32s3_gpspi_read,
    .write = esp32s3_gpspi_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

static void esp32s3_gpspi_reset_hold(Object *obj, ResetType type)
{
    Esp32s3GpspiState *s = ESP32S3_GPSPI(obj);

    memset(s->regs, 0, sizeof(s->regs));
    s->regs[R(A_USER)] = 0x800000C0;    /* USR_COMMAND, CS_SETUP, CS_HOLD */
    s->regs[R(A_USER1)] = 0xB8410007;
    s->regs[R(A_USER2)] = 0x78000000;
    s->regs[R(A_MISC)] = 0x0000003E;    /* CS1-CS5 disabled */
    for (int i = 0; i < ESP32S3_GPSPI_CS_COUNT; i++) {
        s->cs_active[i] = false;
    }
    qemu_irq_lower(s->irq);
}

static void esp32s3_gpspi_init(Object *obj)
{
    Esp32s3GpspiState *s = ESP32S3_GPSPI(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &esp32s3_gpspi_ops, s, TYPE_ESP32S3_GPSPI, 0x1000);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);
    s->spi = ssi_create_bus(DEVICE(s), "spi");
    qdev_init_gpio_out_named(DEVICE(s), s->cs_gpio, SSI_GPIO_CS, ESP32S3_GPSPI_CS_COUNT);
}

static void esp32s3_gpspi_class_init(ObjectClass *klass, void *data)
{
    ResettableClass *rc = RESETTABLE_CLASS(klass);
    rc->phases.hold = esp32s3_gpspi_reset_hold;
}

static const TypeInfo esp32s3_gpspi_info = {
    .name = TYPE_ESP32S3_GPSPI,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(Esp32s3GpspiState),
    .instance_init = esp32s3_gpspi_init,
    .class_init = esp32s3_gpspi_class_init,
};

static void esp32s3_gpspi_register_types(void)
{
    type_register_static(&esp32s3_gpspi_info);
}

type_init(esp32s3_gpspi_register_types)
