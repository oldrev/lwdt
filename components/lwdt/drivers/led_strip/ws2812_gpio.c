#include "ws2812_common.h"

#ifdef LWDT_INST_FOREACH_STATUS_OKAY_worldsemi_ws2812_gpio

#include <esp_attr.h>
#include <esp_cpu.h>
#include <esp_private/esp_clk.h>
#include <esp_pm.h>
#include <esp_rom_sys.h>
#include <hal/gpio_ll.h>
#include <soc/gpio_struct.h>

struct ws2812_data {
    struct ws2812_buffer buffer;
#if CONFIG_PM_ENABLE
    esp_pm_lock_handle_t cpu_lock;
#endif
};

static portMUX_TYPE gpio_timing_lock = portMUX_INITIALIZER_UNLOCKED;

static int init_gpio(const struct ws2812_config* cfg, struct ws2812_data* data)
{
    int rc = gpio_set_level(cfg->gpio, 0);
    if (rc == ESP_OK) {
        rc = gpio_set_direction(cfg->gpio, GPIO_MODE_OUTPUT);
    }
#if CONFIG_PM_ENABLE
    if (rc == ESP_OK) {
        rc = esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, NULL, &data->cpu_lock);
    }
#else
    (void)data;
#endif
    return rc;
}

static void IRAM_ATTR gpio_send(gpio_num_t gpio, const uint8_t* bytes, size_t count, uint32_t mhz)
{
    const uint32_t period = mhz * 1250 / 1000;
    const uint32_t high_zero = mhz * 350 / 1000;
    const uint32_t high_one = mhz * 700 / 1000;

    portENTER_CRITICAL(&gpio_timing_lock);
    uint32_t start = esp_cpu_get_cycle_count();
    for (size_t i = 0; i < count; ++i) {
        for (uint8_t mask = 0x80; mask != 0; mask >>= 1) {
            const uint32_t high = (bytes[i] & mask) ? high_one : high_zero;
            while ((uint32_t)(esp_cpu_get_cycle_count() - start) < period) { }
            gpio_ll_set_level(&GPIO, gpio, 1);
            start = esp_cpu_get_cycle_count();
            while ((uint32_t)(esp_cpu_get_cycle_count() - start) < high) { }
            gpio_ll_set_level(&GPIO, gpio, 0);
        }
    }
    portEXIT_CRITICAL(&gpio_timing_lock);
}

static int ws2812_init(const struct drvfx_device* dev)
{
    const struct ws2812_config* cfg = dev->config;
    struct ws2812_data* data = dev->data;
    int rc = ws2812_validate(cfg);
    if (rc != 0) {
        return rc;
    }
    if (cfg->count > 8) {
        return -EINVAL;
    }
    rc = ws2812_buffer_init(&data->buffer, cfg->count * 3);
    if (rc != 0) {
        return rc;
    }
    rc = init_gpio(cfg, data);
    if (rc != 0) {
        ws2812_buffer_destroy(&data->buffer);
    }
    return rc;
}

static int ws2812_update(const struct drvfx_device* dev, const struct led_strip_rgb* pixels, size_t count)
{
    const struct ws2812_config* cfg = dev->config;
    struct ws2812_data* data = dev->data;
    xSemaphoreTake(data->buffer.mutex, portMAX_DELAY);
    ws2812_pack(cfg, data->buffer.bytes, pixels, count);
#if CONFIG_PM_ENABLE
    int rc = esp_pm_lock_acquire(data->cpu_lock);
    if (rc != ESP_OK) {
        xSemaphoreGive(data->buffer.mutex);
        return rc;
    }
#endif
    gpio_send(cfg->gpio, data->buffer.bytes, count * 3, esp_clk_cpu_freq() / 1000000);
#if CONFIG_PM_ENABLE
    esp_pm_lock_release(data->cpu_lock);
#endif
    esp_rom_delay_us(cfg->reset_us);
    xSemaphoreGive(data->buffer.mutex);
    return 0;
}

static const struct led_strip_driver_api ws2812_api = {
    .length = ws2812_length,
    .update_rgb = ws2812_update,
};

#define WS2812_DEFINE(inst, node)                                                                                      \
    static const struct ws2812_config config_##inst = WS2812_CONFIG(node);                                             \
    WS2812_REGISTER(inst, node, worldsemi_ws2812_gpio, ws2812_init, &config_##inst)

LWDT_INST_FOREACH_STATUS_OKAY(worldsemi_ws2812_gpio, WS2812_DEFINE)

#endif
