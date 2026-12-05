#pragma once

#include <driver/gpio.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <drvfx/drivers/led_strip.h>
#include <lwdt/lwdt.h>
#include "lwdt_generated.h"

struct ws2812_config {
    gpio_num_t gpio;
    size_t count;
    uint32_t reset_us;
    const char* order;
};

struct ws2812_buffer {
    SemaphoreHandle_t mutex;
    uint8_t* bytes;
};

int ws2812_validate(const struct ws2812_config* cfg);
int ws2812_buffer_init(struct ws2812_buffer* buffer, size_t size);
void ws2812_buffer_destroy(struct ws2812_buffer* buffer);
size_t ws2812_length(const struct drvfx_device* dev);

static inline uint8_t ws2812_component(const struct led_strip_rgb* pixel, char component)
{
    return component == 'R' ? pixel->r : component == 'G' ? pixel->g : pixel->b;
}

void ws2812_pack(const struct ws2812_config* cfg, uint8_t* bytes, const struct led_strip_rgb* pixels, size_t count);

#define WS2812_CONFIG(node)                                                                                            \
    {                                                                                                                  \
        .gpio = LWDT_PROP(node, gpio), .count = LWDT_PROP(node, chain_length), .order = LWDT_PROP(node, color_order),  \
        .reset_us = LWDT_PROP(node, reset_us)                                                                          \
    }

#define WS2812_REGISTER(inst, node, compat, init, config)                                                              \
    static struct ws2812_data data_##inst;                                                                             \
    DRVFX_DEVICE_DT_INST_DEFINE(inst, compat, LWDT_LABEL(node), init, &data_##inst, config, POST_KERNEL,               \
                                DRVFX_INIT_POST_KERNEL_DEVICE_PRIORITY, &ws2812_api);
