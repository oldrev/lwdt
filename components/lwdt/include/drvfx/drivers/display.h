#pragma once

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "drvfx/drvfx.h"

#ifdef __cplusplus
extern "C" {
#endif

enum display_pixel_format {
    PIXEL_FORMAT_RGB_888 = 1U << 0,
    PIXEL_FORMAT_MONO01 = 1U << 1, /* 0 is black, 1 is lit. */
    PIXEL_FORMAT_MONO10 = 1U << 2, /* 1 is black, 0 is lit. */
    PIXEL_FORMAT_ARGB_8888 = 1U << 3,
    PIXEL_FORMAT_RGB_565 = 1U << 4,
    PIXEL_FORMAT_RGB_565X = 1U << 5,
    PIXEL_FORMAT_L_8 = 1U << 6,
    PIXEL_FORMAT_AL_88 = 1U << 7,
    PIXEL_FORMAT_XRGB_8888 = 1U << 8,
    PIXEL_FORMAT_BGR_888 = 1U << 9,
    PIXEL_FORMAT_ABGR_8888 = 1U << 10,
    PIXEL_FORMAT_RGBA_8888 = 1U << 11,
    PIXEL_FORMAT_BGRA_8888 = 1U << 12,
};

enum display_screen_info {
    SCREEN_INFO_MONO_VTILED = 1U << 0,
    SCREEN_INFO_MONO_MSB_FIRST = 1U << 1,
};

struct display_capabilities {
    uint16_t x_resolution;
    uint16_t y_resolution;
    uint32_t supported_pixel_formats;
    enum display_pixel_format current_pixel_format;
    uint32_t screen_info;
};

struct display_buffer_descriptor {
    size_t buf_size;
    uint16_t width;
    uint16_t height;
    uint16_t pitch; /* Distance in pixels between consecutive rows or tile rows. */
};

struct display_driver_api {
    int (*get_capabilities)(const struct drvfx_device* dev, struct display_capabilities* caps);
    int (*write)(const struct drvfx_device* dev, uint16_t x, uint16_t y, const struct display_buffer_descriptor* desc,
                 const void* buf);
    int (*set_blanked)(const struct drvfx_device* dev, bool blanked);
};

__SYSCALL int display_get_capabilities(const struct drvfx_device* dev, struct display_capabilities* caps)
{
    const struct display_driver_api* api = dev ? dev->api : NULL;
    if (api == NULL || api->get_capabilities == NULL) {
        return -ENOSYS;
    }
    return api->get_capabilities(dev, caps);
}

/* Writes a rectangle using the pixel format and bit order reported by the driver.
 * In vertical tiling, each byte holds eight vertically adjacent pixels.
 */
__SYSCALL int display_write(const struct drvfx_device* dev, uint16_t x, uint16_t y,
                            const struct display_buffer_descriptor* desc, const void* buf)
{
    const struct display_driver_api* api = dev ? dev->api : NULL;
    if (api == NULL || api->write == NULL) {
        return -ENOSYS;
    }
    return api->write(dev, x, y, desc, buf);
}

__SYSCALL int display_set_blanked(const struct drvfx_device* dev, bool blanked)
{
    const struct display_driver_api* api = dev ? dev->api : NULL;
    if (api == NULL || api->set_blanked == NULL) {
        return -ENOSYS;
    }
    return api->set_blanked(dev, blanked);
}

#ifdef __cplusplus
}
#endif
