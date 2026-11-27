/*
 * ESP32-S3 RMT controller, transmit side (PICSimLab host)
 *
 * The register map of components/soc/esp32s3/include/soc/rmt_reg.h: channels
 * 0-3 transmit (CHnCONF0 at 0x20), 4-7 receive (kept, never run). Channel
 * memory is RMTMEM at +0x800, 48 words per channel; a channel's MEM_SIZE
 * blocks follow its own. A transmission walks the channel's memory from its
 * read pointer and hands every item to the host (picsimlab_rmt_event, the
 * ESP32's callback), up to and including the first item with a zero duration
 * (the end marker), then raises TX_END.
 *
 * IDF v5's driver refills the memory ping-pong style: MEM_TX_WRAP_EN, TX_LIM
 * at half the block, and a TX_THR_EVENT interrupt each time TX_LIM items have
 * gone. The chip keeps sending the other half meanwhile; here the channel
 * waits for the interrupt to be cleared instead, as esp32_rmt.c does, since
 * the emulated CPU may not keep up.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 or
 * (at your option) any later version.
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "qemu/module.h"
#include "hw/sysbus.h"
#include "hw/irq.h"
#include "hw/ssi/esp32s3_rmt.h"

extern void (*picsimlab_rmt_event)(const uint8_t channel, const uint32_t config0, const uint32_t value);

#define A_CHDATA        0x00    /* 0x00-0x1C, one per channel */
#define A_TX_CONF0      0x20    /* 0x20-0x2C */
#define A_RX_CONF       0x30    /* 0x30-0x4C, CONF0/CONF1 pairs */
#define A_STATUS        0x50    /* 0x50-0x6C */
#define A_INT_RAW       0x70
#define A_INT_ST        0x74
#define A_INT_ENA       0x78
#define A_INT_CLR       0x7C
#define A_CARRIER       0x80    /* 0x80-0x9C */
#define A_TX_LIM        0xA0    /* 0xA0-0xAC */
#define A_RX_LIM        0xB0    /* 0xB0-0xBC */
#define A_SYS_CONF      0xC0
#define A_TX_SIM        0xC4
#define A_REF_CNT_RST   0xC8
#define A_DATE          0xCC

#define TX_START        (1u << 0)
#define MEM_RD_RST      (1u << 1)
#define APB_MEM_RST     (1u << 2)
#define MEM_TX_WRAP_EN  (1u << 4)
#define TX_STOP         (1u << 7)
#define MEM_SIZE(c)     (((c) >> 16) & 0xF)

#define APB_FIFO_MASK   (1u << 0)

#define INT_TX_END(n)   (1u << (n))
#define INT_TX_THR(n)   (1u << (8 + (n)))

static int rmt_dbg = -1;
#define DBG(...) do { \
        if (rmt_dbg < 0) { rmt_dbg = getenv("S3_RMTDBG") != NULL; } \
        if (rmt_dbg) { fprintf(stderr, "rmt: " __VA_ARGS__); } \
    } while (0)

/* Guest time per item: about one WS2812 bit. */
#define ITEM_NS         1250

static uint32_t mem_words(Esp32s3RmtState *s, int ch)
{
    uint32_t blocks = MEM_SIZE(s->tx_conf0[ch]);
    if (blocks == 0) {
        blocks = 1;
    }
    if (blocks > ESP32S3_RMT_CHANNELS - ch) {
        blocks = ESP32S3_RMT_CHANNELS - ch;
    }
    return blocks * ESP32S3_RMT_CH_WORDS;
}

static void update_irq(Esp32s3RmtState *s)
{
    qemu_set_irq(s->irq, (s->int_raw & s->int_ena) != 0);
}

static void schedule(Esp32s3RmtState *s, uint32_t items)
{
    timer_mod_anticipate_ns(&s->timer,
        qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + (int64_t) ITEM_NS * (items ? items : 1));
}

/* Send what channel `ch` may send now. Returns the number of items sent. */
static uint32_t tx_step(Esp32s3RmtState *s, int ch)
{
    uint32_t size = mem_words(s, ch);
    uint32_t base = ch * ESP32S3_RMT_CH_WORDS;
    uint32_t lim = s->tx_lim[ch] & 0x1FF;
    bool wrap = s->tx_conf0[ch] & MEM_TX_WRAP_EN;
    bool thr_wait = s->int_ena & INT_TX_THR(ch);
    uint32_t sent = 0;

    if (thr_wait && (s->int_raw & INT_TX_THR(ch))) {
        return 0;   /* the refill interrupt has not been served yet */
    }
    /* At most one block per step, so the guest gets time between them. */
    while (sent < size) {
        uint32_t idx = s->rd_ptr[ch];
        if (idx >= size) {
            if (!wrap) {
                /* off the end of its memory with no end marker: stop there */
                s->running[ch] = false;
                s->int_raw |= INT_TX_END(ch);
                break;
            }
            idx %= size;
        }
        uint32_t v = s->mem[(base + idx) % ESP32S3_RMT_MEM_WORDS];
        s->rd_ptr[ch]++;
        sent++;
        DBG("ch%d item %u: %08x\n", ch, s->rd_ptr[ch] - 1, (unsigned) v);
        picsimlab_rmt_event(ch, s->tx_conf0[ch], v);
        if ((v & 0x7FFF) == 0 || ((v >> 16) & 0x7FFF) == 0) {
            s->running[ch] = false;
            s->int_raw |= INT_TX_END(ch);
            break;
        }
        if (lim && ++s->since_thr[ch] >= lim) {
            s->since_thr[ch] = 0;
            s->int_raw |= INT_TX_THR(ch);
            if (thr_wait) {
                break;
            }
        }
    }
    update_irq(s);
    return sent;
}

static void rmt_timer_cb(void *opaque)
{
    Esp32s3RmtState *s = ESP32S3_RMT(opaque);
    uint32_t most = 0;
    bool again = false;

    for (int ch = 0; ch < ESP32S3_RMT_TX_CHANNELS; ch++) {
        if (s->running[ch]) {
            uint32_t n = tx_step(s, ch);
            most = MAX(most, n);
            again |= s->running[ch] && n > 0;
        }
    }
    if (again) {
        schedule(s, most);
    }
}

static void tx_start(Esp32s3RmtState *s, int ch)
{
    s->running[ch] = true;
    s->since_thr[ch] = 0;
    schedule(s, 1);
}

static uint64_t esp32s3_rmt_read_reg(Esp32s3RmtState *s, hwaddr addr);

static uint64_t esp32s3_rmt_read(void *opaque, hwaddr addr, unsigned int size)
{
    Esp32s3RmtState *s = ESP32S3_RMT(opaque);
    uint64_t r = esp32s3_rmt_read_reg(s, addr);
    if (addr < ESP32S3_RMT_MEM_OFFSET) {
        DBG("R %03x = %08x\n", (unsigned) addr, (unsigned) r);
    }
    return r;
}

static uint64_t esp32s3_rmt_read_reg(Esp32s3RmtState *s, hwaddr addr)
{

    if (addr >= ESP32S3_RMT_MEM_OFFSET && addr < ESP32S3_RMT_MEM_OFFSET + 4 * ESP32S3_RMT_MEM_WORDS) {
        return s->mem[(addr - ESP32S3_RMT_MEM_OFFSET) / 4];
    }
    switch (addr) {
    case A_TX_CONF0 ... A_TX_CONF0 + 0xC:
        return s->tx_conf0[(addr - A_TX_CONF0) / 4] & ~(TX_START | MEM_RD_RST | APB_MEM_RST | TX_STOP);
    case A_RX_CONF ... A_RX_CONF + 0x1C:
        return s->rx_conf[(addr - A_RX_CONF) / 8][((addr - A_RX_CONF) / 4) & 1];
    case A_STATUS ... A_STATUS + 0x1C: {
        int ch = (addr - A_STATUS) / 4;
        if (ch < ESP32S3_RMT_TX_CHANNELS) {
            /* MEM_RADDR_EX, APB_MEM_WADDR (offset 11), STATE (0 = idle) */
            return ((s->rd_ptr[ch] % mem_words(s, ch)) & 0x3FF) |
                   ((s->apb_wr[ch] & 0x3FF) << 11) |
                   (s->running[ch] ? (1u << 22) : 0);
        }
        return 0;
    }
    case A_INT_RAW:
        return s->int_raw;
    case A_INT_ST:
        return s->int_raw & s->int_ena;
    case A_INT_ENA:
        return s->int_ena;
    case A_CARRIER ... A_CARRIER + 0x1C:
        return s->carrier[(addr - A_CARRIER) / 4];
    case A_TX_LIM ... A_TX_LIM + 0xC:
        return s->tx_lim[(addr - A_TX_LIM) / 4];
    case A_RX_LIM ... A_RX_LIM + 0xC:
        return s->rx_lim[(addr - A_RX_LIM) / 4];
    case A_SYS_CONF:
        return s->sys_conf;
    case A_TX_SIM:
        return s->tx_sim;
    case A_DATE:
        return 0x2101181;
    }
    return 0;
}

static void esp32s3_rmt_write(void *opaque, hwaddr addr, uint64_t value, unsigned int size)
{
    Esp32s3RmtState *s = ESP32S3_RMT(opaque);

    if (addr >= ESP32S3_RMT_MEM_OFFSET && addr < ESP32S3_RMT_MEM_OFFSET + 4 * ESP32S3_RMT_MEM_WORDS) {
        s->mem[(addr - ESP32S3_RMT_MEM_OFFSET) / 4] = value;
        return;
    }
    DBG("W %03x = %08x\n", (unsigned) addr, (unsigned) value);
    switch (addr) {
    case A_CHDATA ... A_CHDATA + 0x1C: {
        /* APB FIFO access (SYS_CONF.APB_FIFO_MASK clear): the next word of
         * the channel's memory */
        int ch = (addr - A_CHDATA) / 4;
        uint32_t words = ch < ESP32S3_RMT_TX_CHANNELS ? mem_words(s, ch) : ESP32S3_RMT_CH_WORDS;
        s->mem[(ch * ESP32S3_RMT_CH_WORDS + s->apb_wr[ch] % words) % ESP32S3_RMT_MEM_WORDS] = value;
        s->apb_wr[ch]++;
        break;
    }
    case A_TX_CONF0 ... A_TX_CONF0 + 0xC: {
        int ch = (addr - A_TX_CONF0) / 4;
        s->tx_conf0[ch] = value;
        if (value & MEM_RD_RST) {
            s->rd_ptr[ch] = 0;
            s->since_thr[ch] = 0;
        }
        if (value & APB_MEM_RST) {
            s->apb_wr[ch] = 0;
        }
        if (value & TX_STOP) {
            s->running[ch] = false;
        }
        if (value & TX_START) {
            tx_start(s, ch);
        }
        break;
    }
    case A_RX_CONF ... A_RX_CONF + 0x1C:
        s->rx_conf[(addr - A_RX_CONF) / 8][((addr - A_RX_CONF) / 4) & 1] = value;
        break;
    case A_INT_ENA:
        s->int_ena = value;
        update_irq(s);
        /* a channel waiting on a refill whose interrupt was just disabled
         * (the encoder has nothing more) goes on */
        schedule(s, 1);
        break;
    case A_INT_CLR: {
        uint32_t thr_cleared = s->int_raw & value & 0xF00;
        s->int_raw &= ~value;
        update_irq(s);
        if (thr_cleared) {
            /* a refill was served: carry on at once */
            schedule(s, 1);
        }
        break;
    }
    case A_CARRIER ... A_CARRIER + 0x1C:
        s->carrier[(addr - A_CARRIER) / 4] = value;
        break;
    case A_TX_LIM ... A_TX_LIM + 0xC:
        s->tx_lim[(addr - A_TX_LIM) / 4] = value;
        break;
    case A_RX_LIM ... A_RX_LIM + 0xC:
        s->rx_lim[(addr - A_RX_LIM) / 4] = value;
        break;
    case A_SYS_CONF:
        s->sys_conf = value;
        break;
    case A_TX_SIM:
        s->tx_sim = value;
        break;
    }
}

static const MemoryRegionOps esp32s3_rmt_ops = {
    .read = esp32s3_rmt_read,
    .write = esp32s3_rmt_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
};

static void esp32s3_rmt_reset_hold(Object *obj, ResetType type)
{
    Esp32s3RmtState *s = ESP32S3_RMT(obj);

    timer_del(&s->timer);
    for (int ch = 0; ch < ESP32S3_RMT_TX_CHANNELS; ch++) {
        s->tx_conf0[ch] = 0x00010200;   /* DIV_CNT 2, MEM_SIZE 1 */
        s->tx_lim[ch] = 0x80;
        s->running[ch] = false;
        s->rd_ptr[ch] = 0;
        s->since_thr[ch] = 0;
    }
    memset(s->apb_wr, 0, sizeof(s->apb_wr));
    s->int_raw = 0;
    s->int_ena = 0;
    s->sys_conf = 0x05010001;
    qemu_irq_lower(s->irq);
}

static void esp32s3_rmt_init(Object *obj)
{
    Esp32s3RmtState *s = ESP32S3_RMT(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &esp32s3_rmt_ops, s, TYPE_ESP32S3_RMT, 0x1000);
    sysbus_init_mmio(sbd, &s->iomem);
    sysbus_init_irq(sbd, &s->irq);
    timer_init_ns(&s->timer, QEMU_CLOCK_VIRTUAL, rmt_timer_cb, s);
}

static void esp32s3_rmt_class_init(ObjectClass *klass, void *data)
{
    ResettableClass *rc = RESETTABLE_CLASS(klass);
    rc->phases.hold = esp32s3_rmt_reset_hold;
}

static const TypeInfo esp32s3_rmt_info = {
    .name = TYPE_ESP32S3_RMT,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(Esp32s3RmtState),
    .instance_init = esp32s3_rmt_init,
    .class_init = esp32s3_rmt_class_init,
};

static void esp32s3_rmt_register_types(void)
{
    type_register_static(&esp32s3_rmt_info);
}

type_init(esp32s3_rmt_register_types)
