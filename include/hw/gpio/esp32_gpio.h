#pragma once

#include "hw/sysbus.h"
#include "hw/hw.h"
#include "hw/registerfields.h"

#define TYPE_ESP32_GPIO "esp32.gpio"
#define ESP32_GPIO(obj)             OBJECT_CHECK(Esp32GpioState, (obj), TYPE_ESP32_GPIO)
#define ESP32_GPIO_GET_CLASS(obj)   OBJECT_GET_CLASS(Esp32GpioClass, obj, TYPE_ESP32_GPIO)
#define ESP32_GPIO_CLASS(klass)     OBJECT_CLASS_CHECK(Esp32GpioClass, klass, TYPE_ESP32_GPIO)

REG32(GPIO_STRAP, 0x0038)

/* Pins the model has room for: 40 on the ESP32, 49 on the ESP32-S3. */
#define ESP32_GPIO_MAX 64

#define ESP32_STRAP_MODE_FLASH_BOOT 0x12
#define ESP32_STRAP_MODE_UART_BOOT  0x0f

typedef struct Esp32GpioState {
    SysBusDevice parent_obj;

    MemoryRegion iomem;
    qemu_irq irq;
    uint32_t gpio_out;
    uint32_t gpio_out1;
    uint32_t strap_mode;
    uint32_t gpio_in;
    uint32_t gpio_in1;
    uint32_t gpio_status;
    uint32_t gpio_status1;
    uint32_t gpio_pcpu_int;
    uint32_t gpio_pcpu_int1;
    uint32_t gpio_acpu_int;
    uint32_t gpio_acpu_int1;
    uint32_t gpio_enable;
    /* GPIO32 and up (bank 1): outputs up to GPIO33 on the ESP32, GPIO48 on the ESP32-S3. */
    uint32_t gpio_enable1;
    uint32_t gpio_pin[ESP32_GPIO_MAX];
    uint32_t gpio_in_sel[256];
    uint32_t gpio_out_sel[ESP32_GPIO_MAX];
    qemu_irq gpios[ESP32_GPIO_MAX];
    qemu_irq gpios_dir[ESP32_GPIO_MAX];
    qemu_irq gpios_sync[1];
} Esp32GpioState;

#define ESP32_GPIOS "esp32_gpios"
#define ESP32_GPIOS_IN "esp32_gpios_in"
#define ESP32_GPIOS_DIR "esp32_gpios_dir"
#define ESP32_GPIOS_SYNC "esp32_gpios_sync"

typedef struct Esp32GpioClass {
    SysBusDeviceClass parent_class;
} Esp32GpioClass;
