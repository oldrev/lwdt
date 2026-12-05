#include "ws2812_common.h"

#ifdef LWDT_INST_FOREACH_STATUS_OKAY_worldsemi_ws2812_rmt

#include <driver/rmt_tx.h>
#include <esp_rom_sys.h>
#include <soc/soc_caps.h>

struct ws2812_data {
    struct ws2812_buffer buffer;
    rmt_channel_handle_t rmt;
    rmt_encoder_handle_t encoder;
};

static int init_rmt(const struct ws2812_config* cfg, struct ws2812_data* data)
{
    const rmt_tx_channel_config_t tx = {
        .gpio_num = cfg->gpio,
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 20000000,
        .mem_block_symbols = SOC_RMT_MEM_WORDS_PER_CHANNEL,
        .trans_queue_depth = 1,
    };
    int rc = rmt_new_tx_channel(&tx, &data->rmt);
    if (rc != ESP_OK) {
        return rc;
    }

    const rmt_bytes_encoder_config_t encoder = {
        .bit0 = { .level0 = 1, .duration0 = 7, .level1 = 0, .duration1 = 18 },
        .bit1 = { .level0 = 1, .duration0 = 14, .level1 = 0, .duration1 = 11 },
        .flags.msb_first = 1,
    };
    rc = rmt_new_bytes_encoder(&encoder, &data->encoder);
    if (rc == ESP_OK) {
        rc = rmt_enable(data->rmt);
        if (rc != ESP_OK) {
            rmt_del_encoder(data->encoder);
        }
    }
    if (rc != ESP_OK) {
        rmt_del_channel(data->rmt);
    }
    return rc;
}

static int ws2812_init(const struct drvfx_device* dev)
{
    const struct ws2812_config* cfg = dev->config;
    struct ws2812_data* data = dev->data;
    int rc = ws2812_validate(cfg);
    if (rc != 0) {
        return rc;
    }

    rc = ws2812_buffer_init(&data->buffer, cfg->count * 3);
    if (rc != 0) {
        return rc;
    }
    rc = init_rmt(cfg, data);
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
    const rmt_transmit_config_t tx = { 0 };
    int rc = rmt_transmit(data->rmt, data->encoder, data->buffer.bytes, count * 3, &tx);
    if (rc == ESP_OK) {
        rc = rmt_tx_wait_all_done(data->rmt, -1);
        esp_rom_delay_us(cfg->reset_us);
    }
    xSemaphoreGive(data->buffer.mutex);
    return rc;
}

static const struct led_strip_driver_api ws2812_api = {
    .length = ws2812_length,
    .update_rgb = ws2812_update,
};

#define WS2812_DEFINE(inst, node)                                                                                      \
    static const struct ws2812_config config_##inst = WS2812_CONFIG(node);                                             \
    WS2812_REGISTER(inst, node, worldsemi_ws2812_rmt, ws2812_init, &config_##inst)

LWDT_INST_FOREACH_STATUS_OKAY(worldsemi_ws2812_rmt, WS2812_DEFINE)

#endif
