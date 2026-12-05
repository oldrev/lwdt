#include <stdlib.h>
#include <string.h>

#include "ws2812_common.h"

int ws2812_validate(const struct ws2812_config* cfg)
{
    if (!GPIO_IS_VALID_OUTPUT_GPIO(cfg->gpio) || cfg->count == 0 || cfg->count > 4096 || cfg->reset_us < 50
        || cfg->reset_us > 1000 || strlen(cfg->order) != 3 || strchr(cfg->order, 'R') == NULL
        || strchr(cfg->order, 'G') == NULL || strchr(cfg->order, 'B') == NULL) {
        return -EINVAL;
    }
    return 0;
}

int ws2812_buffer_init(struct ws2812_buffer* buffer, size_t size)
{
    buffer->bytes = calloc(size, 1);
    if (buffer->bytes == NULL) {
        return -ENOMEM;
    }
    buffer->mutex = xSemaphoreCreateMutex();
    if (buffer->mutex == NULL) {
        free(buffer->bytes);
        return -ENOMEM;
    }
    return 0;
}

void ws2812_buffer_destroy(struct ws2812_buffer* buffer)
{
    vSemaphoreDelete(buffer->mutex);
    free(buffer->bytes);
}

size_t ws2812_length(const struct drvfx_device* dev)
{
    const struct ws2812_config* cfg = dev->config;
    return cfg->count;
}

void ws2812_pack(const struct ws2812_config* cfg, uint8_t* bytes, const struct led_strip_rgb* pixels, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        for (size_t channel = 0; channel < 3; ++channel) {
            *bytes++ = ws2812_component(&pixels[i], cfg->order[channel]);
        }
    }
}
