/*
 * The PICSimLab host API of libqemu-xtensa, for more than one machine.
 *
 * The qemu_picsimlab_* functions the host calls (set a pin, read an internal
 * table, feed a UART...) and the callbacks it registers live once in
 * esp32_picsimlab.c. A machine other than esp32-picsimlab in the same library
 * (esp32s3-picsimlab) installs its own implementation of the machine-specific
 * calls at init; esp32-picsimlab keeps its built-in ones.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 or
 * (at your option) any later version.
 */
#ifndef HW_XTENSA_PICSIMLAB_MACHINE_H
#define HW_XTENSA_PICSIMLAB_MACHINE_H

#include "qemu/osdep.h"

typedef struct PicsimlabMachineOps {
    void (*set_pin)(int pin, int value);
    void (*set_apin)(int chn, int value);
    uint32_t *(*get_internals)(int cfg);
    uint32_t (*get_tiocm)(void);
    int (*flash_dump)(int64_t offset, void *buf, int bytes);
    void (*uart_receive)(int id, const uint8_t *buf, int size);
} PicsimlabMachineOps;

/* Called by a machine's init: the host API then calls these. */
void picsimlab_set_machine_ops(const PicsimlabMachineOps *ops);

/* The pin map the host registered (pinmap[0] = count, pinmap[i] = GPIO of
 * host pin i, -1 none), or NULL. */
const short int *picsimlab_get_pinmap(void);

/* The emulated display for the host (esp_rgb_host_frame). */
uint8_t *qemu_picsimlab_get_framebuffer(uint32_t *width, uint32_t *height, uint32_t *bpp, uint32_t *serial);
/* Present when the esp32s3-picsimlab machine has its WiFi MAC (esp32s3_wifi):
 * a host attaches -nic model=esp32s3_wifi only to a library exporting it. */
int qemu_picsimlab_esp32s3_wifi(void);

/* The host's callbacks (esp32_picsimlab.c). */
extern void (*picsimlab_write_pin)(int pin, int value);
extern void (*picsimlab_dir_pin)(int pin, int value);
extern uint8_t (*picsimlab_spi_event)(const uint8_t id, const uint16_t event);

#endif
