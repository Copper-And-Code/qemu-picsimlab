/*
 * ESP32-S3 GPIO emulation
 *
 * Copyright (c) 2023 Espressif Systems (Shanghai) Co. Ltd.
 *
 * The ESP32-S3 register map (pins, input and output matrix at other offsets
 * than the ESP32's, GPIO32-48 as outputs through OUT1/ENABLE1) and its 49 pins
 * on the PICSimLab outputs: Copper and Code, 2026.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 or
 * (at your option) any later version.
 */

#include "qemu/osdep.h"
#include "qemu/log.h"
#include "qemu/error-report.h"
#include "qapi/error.h"
#include "hw/hw.h"
#include "hw/sysbus.h"
#include "hw/registerfields.h"
#include "hw/irq.h"
#include "hw/qdev-properties.h"
#include "hw/gpio/esp32s3_gpio.h"

#define ESP32S3_GPIO_COUNT 49

/* Register offsets: components/soc/esp32s3/include/soc/gpio_reg.h */
#define S3_OUT          0x04
#define S3_OUT_W1TS     0x08
#define S3_OUT_W1TC     0x0C
#define S3_OUT1         0x10
#define S3_OUT1_W1TS    0x14
#define S3_OUT1_W1TC    0x18
#define S3_ENABLE       0x20
#define S3_ENABLE_W1TS  0x24
#define S3_ENABLE_W1TC  0x28
#define S3_ENABLE1      0x2C
#define S3_ENABLE1_W1TS 0x30
#define S3_ENABLE1_W1TC 0x34
#define S3_STRAP        0x38
#define S3_IN           0x3C
#define S3_IN1          0x40
#define S3_STATUS       0x44
#define S3_STATUS_W1TS  0x48
#define S3_STATUS_W1TC  0x4C
#define S3_STATUS1      0x50
#define S3_STATUS1_W1TS 0x54
#define S3_STATUS1_W1TC 0x58
#define S3_PCPU_INT     0x5C
#define S3_PCPU_INT1    0x68
#define S3_PIN0         0x74
#define S3_IN_SEL0      0x154
#define S3_OUT_SEL0     0x554

#define BANK1_MASK ((1u << (ESP32S3_GPIO_COUNT - 32)) - 1)

static uint64_t esp32s3_gpio_read(void *opaque, hwaddr addr, unsigned int size)
{
    Esp32GpioState *s = ESP32_GPIO(opaque);
    uint64_t r = 0;

    switch (addr) {
    case S3_OUT:
        r = s->gpio_out;
        break;
    case S3_OUT1:
        r = s->gpio_out1;
        break;
    case S3_ENABLE:
        r = s->gpio_enable;
        break;
    case S3_ENABLE1:
        r = s->gpio_enable1;
        break;
    case S3_STRAP:
        r = s->strap_mode;
        break;
    case S3_IN:
        qemu_set_irq(s->gpios_sync[0], -1); /* request sync */
        r = s->gpio_in;
        break;
    case S3_IN1:
        qemu_set_irq(s->gpios_sync[0], -1);
        r = s->gpio_in1;
        break;
    case S3_STATUS:
        r = s->gpio_status;
        break;
    case S3_STATUS1:
        r = s->gpio_status1;
        break;
    case S3_PCPU_INT:
        r = s->gpio_pcpu_int | s->gpio_acpu_int;
        break;
    case S3_PCPU_INT1:
        r = s->gpio_pcpu_int1 | s->gpio_acpu_int1;
        break;
    default:
        break;
    }
    if (addr >= S3_PIN0 && addr < S3_PIN0 + 4 * ESP32S3_GPIO_COUNT) {
        r = s->gpio_pin[(addr - S3_PIN0) / 4];
    } else if (addr >= S3_IN_SEL0 && addr < S3_IN_SEL0 + 4 * 256) {
        r = s->gpio_in_sel[(addr - S3_IN_SEL0) / 4];
    } else if (addr >= S3_OUT_SEL0 && addr < S3_OUT_SEL0 + 4 * ESP32S3_GPIO_COUNT) {
        r = s->gpio_out_sel[(addr - S3_OUT_SEL0) / 4];
    }
    return r;
}

/* Clear the interrupt of the pins in `value` (bank 0 or 1), unless a level
 * interrupt of one of them is still asserted. */
static void clear_status(Esp32GpioState *s, int bank, uint32_t value)
{
    uint32_t in = bank ? s->gpio_in1 : s->gpio_in;
    for (int i = 0; i < 32; i++) {
        if ((1u << i) & value) {
            int int_type = (s->gpio_pin[i + 32 * bank] >> 7) & 7;
            if ((int_type == 4 && !(in & (1u << i))) || (int_type == 5 && (in & (1u << i)))) {
                return;
            }
        }
    }
    if (bank) {
        s->gpio_status1 &= ~value;
        s->gpio_pcpu_int1 &= ~value;
        s->gpio_acpu_int1 &= ~value;
    } else {
        s->gpio_status &= ~value;
        s->gpio_pcpu_int &= ~value;
        s->gpio_acpu_int &= ~value;
    }
    qemu_set_irq(s->irq, 0);
}

/* Report the outputs and directions that changed in one bank. */
static void update_bank(Esp32GpioState *s, int bank, uint32_t oldout, uint32_t oldenable)
{
    uint32_t out = bank ? s->gpio_out1 : s->gpio_out;
    uint32_t enable = bank ? s->gpio_enable1 : s->gpio_enable;
    uint32_t *in = bank ? &s->gpio_in1 : &s->gpio_in;
    int count = bank ? ESP32S3_GPIO_COUNT - 32 : 32;

    if (out != oldout || enable != oldenable) {
        uint32_t diff = (out ^ oldout) | (enable ^ oldenable);
        for (int i = 0; i < count; i++) {
            if (((1u << i) & diff) && ((1u << i) & enable)) {
                qemu_set_irq(s->gpios[i + 32 * bank], (out & (1u << i)) ? 1 : 0);
                if (out & (1u << i)) {
                    *in |= (1u << i);
                } else {
                    *in &= ~(1u << i);
                }
            }
        }
    }
    if (enable != oldenable) {
        uint32_t diff = enable ^ oldenable;
        for (int i = 0; i < count; i++) {
            if ((1u << i) & diff) {
                qemu_set_irq(s->gpios_dir[i + 32 * bank], (enable & (1u << i)) ? 1 : 0);
            }
        }
    }
}

static void esp32s3_gpio_write(void *opaque, hwaddr addr, uint64_t value, unsigned int size)
{
    Esp32GpioState *s = ESP32_GPIO(opaque);
    uint32_t oldout = s->gpio_out, oldenable = s->gpio_enable;
    uint32_t oldout1 = s->gpio_out1, oldenable1 = s->gpio_enable1;

    switch (addr) {
    case S3_OUT:          s->gpio_out = value; break;
    case S3_OUT_W1TS:     s->gpio_out |= value; break;
    case S3_OUT_W1TC:     s->gpio_out &= ~value; break;
    case S3_OUT1:         s->gpio_out1 = value & BANK1_MASK; break;
    case S3_OUT1_W1TS:    s->gpio_out1 |= value & BANK1_MASK; break;
    case S3_OUT1_W1TC:    s->gpio_out1 &= ~value; break;
    case S3_ENABLE:       s->gpio_enable = value; break;
    case S3_ENABLE_W1TS:  s->gpio_enable |= value; break;
    case S3_ENABLE_W1TC:  s->gpio_enable &= ~value; break;
    case S3_ENABLE1:      s->gpio_enable1 = value & BANK1_MASK; break;
    case S3_ENABLE1_W1TS: s->gpio_enable1 |= value & BANK1_MASK; break;
    case S3_ENABLE1_W1TC: s->gpio_enable1 &= ~value; break;
    case S3_STRAP:        s->strap_mode = value; break;
    case S3_STATUS:       s->gpio_status = value; break;
    case S3_STATUS_W1TS:  s->gpio_status |= value; break;
    case S3_STATUS_W1TC:  clear_status(s, 0, value); break;
    case S3_STATUS1:      s->gpio_status1 = value; break;
    case S3_STATUS1_W1TS: s->gpio_status1 |= value; break;
    case S3_STATUS1_W1TC: clear_status(s, 1, value); break;
    default:
        break;
    }
    if (addr >= S3_PIN0 && addr < S3_PIN0 + 4 * ESP32S3_GPIO_COUNT) {
        s->gpio_pin[(addr - S3_PIN0) / 4] = value;
    } else if (addr >= S3_IN_SEL0 && addr < S3_IN_SEL0 + 4 * 256) {
        int n = (addr - S3_IN_SEL0) / 4;
        s->gpio_in_sel[n] = value;
        qemu_set_irq(s->gpios_sync[0], (0x1000 | n)); /* report in sel cfg change */
    } else if (addr >= S3_OUT_SEL0 && addr < S3_OUT_SEL0 + 4 * ESP32S3_GPIO_COUNT) {
        int n = (addr - S3_OUT_SEL0) / 4;
        s->gpio_out_sel[n] = value;
        qemu_set_irq(s->gpios_sync[0], (0x2000 | n)); /* report out sel cfg change */
    }

    update_bank(s, 0, oldout, oldenable);
    update_bank(s, 1, oldout1, oldenable1);
}

static const MemoryRegionOps gpio_ops = {
    .read = esp32s3_gpio_read,
    .write = esp32s3_gpio_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
};

static void esp32s3_gpio_init(Object *obj)
{
    ESP32S3GPIOState *s = ESP32S3_GPIO(obj);
    /* Set the default value for the property */
    object_property_set_int(obj, "strap_mode", ESP32S3_STRAP_MODE_FLASH_BOOT, &error_fatal);
    /* The S3 register map replaces the ESP32's (same region, as esp32c3_gpio.c does). */
    memory_region_init_io(&s->parent.iomem, obj, &gpio_ops, s, TYPE_ESP32S3_GPIO, 0x1000);
}

/* If we need to override any function from the parent (reset, realize, ...), it shall be done
 * in this class_init function */
static void esp32s3_gpio_class_init(ObjectClass *klass, void *data)
{
}

static const TypeInfo esp32s3_gpio_info = {
    .name = TYPE_ESP32S3_GPIO,
    .parent = TYPE_ESP32_GPIO,
    .instance_size = sizeof(ESP32S3GPIOState),
    .instance_init = esp32s3_gpio_init,
    .class_init = esp32s3_gpio_class_init,
    .class_size = sizeof(ESP32S3GPIOClass),
};

static void esp32s3_gpio_register_types(void)
{
    type_register_static(&esp32s3_gpio_info);
}

type_init(esp32s3_gpio_register_types)
