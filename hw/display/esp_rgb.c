/*
 * ESP Display RGB emulation
 *
 * Copyright (c) 2023 Espressif Systems (Shanghai) Co. Ltd.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 or
 * (at your option) any later version.
 */

#include "qemu/osdep.h"
#include "qemu/module.h"
#include "qapi/error.h"
#include "sysemu/sysemu.h"
#include "hw/sysbus.h"
#include "hw/irq.h"
#include "hw/display/esp_rgb.h"
#include "ui/console.h"
#include "qemu/error-report.h"
#include "sysemu/dma.h"
#include "exec/address-spaces.h"

#define RGB_WARNING 1
#define RGB_DEBUG   0

#define RGB_VERSION_MAJOR 0
#define RGB_VERSION_MINOR 2

static void rgb_apply_update(ESPRgbState *s);

static void update_rgb_surface(ESPRgbState* s){
    DisplaySurface *surface;
    switch (s->bpp){
        case BPP_32:
            surface = qemu_create_displaysurface_from(
                s->width, s->height,
                PIXMAN_x8r8g8b8,
                s->width * 4, NULL
            );
            break;
        case BPP_16:
            surface= qemu_create_displaysurface_from(
                s->width, s->height,
                PIXMAN_r5g6b5,
                s->width * 2, NULL
            );
            break;
        default:
            warn_report("[ESP RGB] Invalid %d bpp value", s->bpp);
            return;
    }
    surface->flags = QEMU_ALLOCATED_FLAG;
    dpy_gfx_replace_surface(s->con, surface);
};

static uint64_t esp_rgb_read(void *opaque, hwaddr addr, unsigned int size)
{
    ESPRgbState *s = ESP_RGB(opaque);
    uint32_t r = 0;

    /* Only accept 32-bit transactions */
    if (size != sizeof(uint32_t)) {
        return r;
    }

    switch(addr) {
        case A_RGB_VERSION:
            r = FIELD_DP32(r, RGB_VERSION, MAJOR, RGB_VERSION_MAJOR);
            r = FIELD_DP32(r, RGB_VERSION, MINOR, RGB_VERSION_MINOR);
            break;

        case A_RGB_WIN_SIZE:
            r = FIELD_DP32(r, RGB_WIN_SIZE, WIDTH, s->width);
            r = FIELD_DP32(r, RGB_WIN_SIZE, HEIGHT, s->height);
            break;

        case A_RGB_UPDATE_FROM:
            r = FIELD_DP32(r, RGB_UPDATE_FROM, X, s->from_x);
            r = FIELD_DP32(r, RGB_UPDATE_FROM, Y, s->from_y);
            break;

        case A_RGB_UPDATE_TO:
            r = FIELD_DP32(r, RGB_UPDATE_TO, X, s->to_x);
            r = FIELD_DP32(r, RGB_UPDATE_TO, Y, s->to_y);
            break;

        case A_RGB_UPDATE_CONTENT:
            r = s->color_content;
            break;

        case A_RGB_UPDATE_STATUS:
            r = s->update_area;
            break;

        case A_RGB_BPP_VALUE:
            r = s->bpp;
            break;

        default:
#if RGB_WARNING
            warn_report("[ESP RGB] Unsupported read to 0x%lx", (unsigned long) addr);
#endif
            break;
    }

#if RGB_DEBUG
    info_report("[ESP RGB] Reading 0x%lx (0x%x)", addr, r);
#endif

    return r;
}


static void esp_rgb_write(void *opaque, hwaddr addr,
                       uint64_t value, unsigned int size)
{
    ESPRgbState *s = ESP_RGB(opaque);
    uint32_t width = 0;
    uint32_t height = 0;

    /* Only accept 32-bit transactions */
    if (size != sizeof(uint32_t)) {
        return;
    }

#if RGB_DEBUG
    info_report("[ESP RGB] Writing 0x%lx = %08lx", addr, value);
#endif

    switch(addr) {
        case A_RGB_WIN_SIZE:
            width = FIELD_EX32(value, RGB_WIN_SIZE, WIDTH);
            height = FIELD_EX32(value, RGB_WIN_SIZE, HEIGHT);

            /* Check the bounds of the new window size */
            s->width = MIN(width, ESP_RGB_MAX_WIDTH);
            s->height = MIN(height, ESP_RGB_MAX_HEIGHT);
            /* Make sure it's bigger than 10x10 */
            s->width = MAX(s->width, 10);
            s->height = MAX(s->height, 10);

            /* Update the window size */
            s->do_update_surface = true;
            break;

        case A_RGB_UPDATE_STATUS:
            s->update_area = FIELD_EX32(value, RGB_UPDATE_STATUS, ENA) != 0;
            rgb_apply_update(s);
            break;

        case A_RGB_UPDATE_FROM:
            s->from_x = FIELD_EX32(value, RGB_UPDATE_FROM, X);
            s->from_y = FIELD_EX32(value, RGB_UPDATE_FROM, Y);
            break;

        case A_RGB_UPDATE_TO:
            s->to_x = FIELD_EX32(value, RGB_UPDATE_TO, X);
            s->to_y = FIELD_EX32(value, RGB_UPDATE_TO, Y);
            break;

        case A_RGB_UPDATE_CONTENT:
            s->color_content = (uint32_t) value;
            break;

        case A_RGB_BPP_VALUE:
            s->bpp = (BppEnum) value;
            s->do_update_surface = true;
            break;

        default:
#if RGB_WARNING
            warn_report("[ESP RGB] Unsupported write to 0x%lx (%08lx)", (unsigned long) addr, (unsigned long) value);
#endif
            break;
    }

}


/* The display the host reads (esp_rgb_host_frame): the last one realized. */
static ESPRgbState *host_rgb;
/* Windows the guest has completed, for the host to notice a new picture. */
static uint32_t host_frame_serial;

static void rgb_update(void* opaque)
{
    rgb_apply_update((ESPRgbState*) opaque);
}

/* Copy the area the guest described into the surface. Done at once when the
 * guest sets UPDATE_STATUS.ENA, not only on a GUI refresh: a host that runs
 * QEMU without a display (PICSimLab, Velxio) has no refresh, and reads the
 * surface through esp_rgb_host_frame(). */
static void rgb_apply_update(ESPRgbState *s)
{
    if (s->con && s->do_update_surface) {
        update_rgb_surface(s);
        s->do_update_surface = false;
    }

    if (s->con && s->update_area) {
        uint32_t src = s->color_content;
        AddressSpace* src_as = NULL;

        /* Since we are in a 32bpp configuration, it's enough to cast the framebuffer
         * as a uint32_t pointer */
        const int bpp = s->bpp;
        uint8_t* data = surface_data(qemu_console_surface(s->con));

        /* Width and height of the area to update */
        const int width = s->to_x - s->from_x;
        const int height = s->to_y - s->from_y;
        const int bytes_per_pixel = bpp/8;
        const int total_bytes = width * height * bytes_per_pixel;

        if (address_space_access_valid(&s->vram_as, src, total_bytes, false, MEMTXATTRS_UNSPECIFIED)) {
            src_as = &s->vram_as;
        } else if (address_space_access_valid(&s->intram_as, src, total_bytes, false, MEMTXATTRS_UNSPECIFIED)) {
            src_as = &s->intram_as;
        } else if (address_space_access_valid(&address_space_memory, src, total_bytes, false, MEMTXATTRS_UNSPECIFIED)) {
            /* Any address the CPU sees, e.g. a frame buffer in PSRAM through
             * the cache's MMU (0x3C000000 on the ESP32-S3): a guest that keeps
             * its frame buffers there shows one without copying it first. */
            src_as = &address_space_memory;
        } else {
            s->update_area = false;
#if RGB_WARNING
            warn_report("[ESP RGB] Invalid color content address or length");
#endif
            return;
        }

        /* Only perform the copy if the area is valid */
        if (width > 0 && height > 0 &&
            (s->from_x + width) <= s->width && (s->from_y + height) <= s->height) {

            uint8_t* dest = data + (s->from_y * s->width + s->from_x) * bytes_per_pixel;

            /* Copy the pixels to the framebuffer */
            for (int i = 0; i < height; i++) {
                dma_memory_read(src_as, src, dest, width * bytes_per_pixel, MEMTXATTRS_UNSPECIFIED);
                /* Go to the next line in the destination */
                dest += s->width * bytes_per_pixel;
                /* Same goes for the source */
                src += width * bytes_per_pixel;
            }

            dpy_gfx_update(s->con, s->from_x, s->from_y, width, height);
            host_frame_serial++;
        }
#if RGB_WARNING
        else {
            warn_report("[ESP RGB] Invalid drawing area");
        }
#endif

        /* Automatically clear the update flag, the guest can re-use the given color_content buffer.
         * It must set it again to trigger another update. */
        s->update_area = false;
    }
}


static void rgb_invalidate(void *opaque)
{
    ESPRgbState* s = (ESPRgbState*) opaque;

    if (s->con) {
        uint32_t* data = surface_data(qemu_console_surface(s->con));

        /* On invalidate, reset the display */
        memset(data, 0, s->width * s->height * 4);
    }
}


static const GraphicHwOps fb_ops = {
    .invalidate = rgb_invalidate,
    .gfx_update  = rgb_update
};


static void esp_rgb_realize(DeviceState *dev, Error **errp)
{
    ESPRgbState* s = ESP_RGB(dev);

    assert(s->intram != NULL);
    host_rgb = s;
    /* Create an address space for internal RAM so that we can read data from it on GUI update */
    address_space_init(&s->intram_as, s->intram, "esp.rgb.intram_as");
}


static const MemoryRegionOps esp_rgb_ops = {
    .read =  esp_rgb_read,
    .write = esp_rgb_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
};


static void esp_rgb_init(Object *obj)
{
    ESPRgbState* s = ESP_RGB(obj);
    SysBusDevice *sbd = SYS_BUS_DEVICE(obj);

    memory_region_init_io(&s->iomem, obj, &esp_rgb_ops, s,
                          TYPE_ESP_RGB, ESP_RGB_IO_SIZE);
    sysbus_init_mmio(sbd, &s->iomem);

    /* Default window size */
    s->width = ESP_RGB_MAX_WIDTH;
    s->height = ESP_RGB_MAX_HEIGHT;
    s->update_area = false;
    s->bpp = DEFAULT_BPP;

    if (s->con == NULL) {
        s->con = graphic_console_init(DEVICE(s), 0, &fb_ops, s);
        /* Resize and use corrent color bpp*/
        update_rgb_surface(s);
        void * data = surface_data(qemu_console_surface(s->con));
        /* Initialize the window to black */
        memset(data, 0, (s->width * s->height * s->bpp) / 8);
    }

    /* Create a memory region that can be used as a framebuffer by the guest */
    memory_region_init_ram(&s->vram, OBJECT(s), "esp-rgb-vram", ESP_RGB_MAX_VRAM_SIZE, &error_abort);

    /* Create an AddressSpace out of the MemoryRegion to be able to perform DMA */
    address_space_init(&s->vram_as, &s->vram, "esp.rgb.vram_as");
}


static void esp_rgb_reset_hold(Object *obj, ResetType type)
{
    ESPRgbState* s = ESP_RGB(obj);

    /* Default window size */
    s->width = ESP_RGB_MAX_WIDTH;
    s->height = ESP_RGB_MAX_HEIGHT;
    s->update_area = false;
    s->from_x = 0;
    s->from_y = 0;
    s->to_x = 0;
    s->to_y = 0;
}


static void esp_rgb_class_init(ObjectClass *klass, void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    ResettableClass *rc = RESETTABLE_CLASS(klass);

    rc->phases.hold = esp_rgb_reset_hold;
    dc->realize = esp_rgb_realize;
}

static const TypeInfo esp_rgb_info = {
    .name = TYPE_ESP_RGB,
    .parent = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(ESPRgbState),
    .instance_init = esp_rgb_init,
    .class_init = esp_rgb_class_init,
};

static void esp_rgb_register_types(void)
{
    type_register_static(&esp_rgb_info);
}

type_init(esp_rgb_register_types)


/* The picture for a host without a display: its size, bits per pixel (16:
 * RGB565, 32: x8r8g8b8), the count of completed updates, and the pixels, row
 * after row (width * bpp / 8 bytes each). NULL when there is no display or
 * its surface is not built yet. Call with the BQL held: a resolution change
 * replaces the surface. */
uint8_t *esp_rgb_host_frame(uint32_t *width, uint32_t *height, uint32_t *bpp, uint32_t *serial)
{
    ESPRgbState *s = host_rgb;
    if (!s || !s->con) {
        return NULL;
    }
    if (s->do_update_surface) {
        update_rgb_surface(s);
        s->do_update_surface = false;
    }
    *width = s->width;
    *height = s->height;
    *bpp = s->bpp;
    *serial = host_frame_serial;
    return surface_data(qemu_console_surface(s->con));
}
