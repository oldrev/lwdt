#pragma once

#include <drvfx/drvfx.h>

#ifdef __cplusplus
extern "C" {
#endif

struct led_strip_rgb {
    uint8_t r;
    uint8_t g;
    uint8_t b;
};

struct led_strip_driver_api {
    size_t (*length)(const struct drvfx_device* dev);
    int (*update_rgb)(const struct drvfx_device* dev, const struct led_strip_rgb* pixels, size_t count);
};

__SYSCALL size_t led_strip_length(const struct drvfx_device* dev)
{
    const struct led_strip_driver_api* api = dev ? dev->api : NULL;
    return api && api->length ? api->length(dev) : 0;
}

/* Send pixels from the start of the strip. Call from task context. */
__SYSCALL int led_strip_update_rgb(const struct drvfx_device* dev, const struct led_strip_rgb* pixels, size_t count)
{
    const struct led_strip_driver_api* api = dev ? dev->api : NULL;
    if (api == NULL || api->update_rgb == NULL) {
        return -ENOSYS;
    }
    if (pixels == NULL || count == 0 || count > led_strip_length(dev)) {
        return -EINVAL;
    }
    return api->update_rgb(dev, pixels, count);
}

#ifdef __cplusplus
}
#endif
