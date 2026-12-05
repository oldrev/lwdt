#include "ws2812_common.h"

#ifdef LWDT_INST_FOREACH_STATUS_OKAY_worldsemi_ws2812_spi

#include <string.h>
#include <driver/spi_master.h>
#include <soc/soc_caps.h>

struct ws2812_spi_config {
    struct ws2812_config common;
    spi_host_device_t host;
    uint32_t spi_hz;
};

struct ws2812_data {
    struct ws2812_buffer buffer;
    size_t reset_bytes;
    spi_device_handle_t spi;
};

static int init_spi(const struct ws2812_spi_config* cfg, struct ws2812_data* data, size_t bytes)
{
    const spi_bus_config_t bus = {
        .mosi_io_num = cfg->common.gpio,
        .miso_io_num = -1,
        .sclk_io_num = -1,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = bytes,
    };
    const spi_dma_chan_t dma = bytes <= SOC_SPI_MAXIMUM_BUFFER_SIZE ? SPI_DMA_DISABLED : SPI_DMA_CH_AUTO;
    int rc = spi_bus_initialize(cfg->host, &bus, dma);
    if (rc != ESP_OK) {
        return rc;
    }
    const spi_device_interface_config_t device = {
        .clock_speed_hz = cfg->spi_hz,
        .spics_io_num = -1,
        .queue_size = 1,
    };
    rc = spi_bus_add_device(cfg->host, &device, &data->spi);
    if (rc != ESP_OK) {
        spi_bus_free(cfg->host);
    }
    return rc;
}

static uint32_t spi_encode(uint8_t value)
{
    uint32_t encoded = 0;
    for (uint8_t mask = 0x80; mask != 0; mask >>= 1) {
        encoded = (encoded << 3) | ((value & mask) ? 0b110 : 0b100);
    }
    return encoded;
}

static int ws2812_init(const struct drvfx_device* dev)
{
    const struct ws2812_config* cfg = dev->config;
    struct ws2812_data* data = dev->data;
    int rc = ws2812_validate(cfg);
    if (rc != 0) {
        return rc;
    }
    const struct ws2812_spi_config* spi = dev->config;
    if (spi->spi_hz == 0) {
        return -EINVAL;
    }
    data->reset_bytes = ((uint64_t)spi->spi_hz * cfg->reset_us + 7999999) / 8000000;
    const size_t bytes = cfg->count * 9 + data->reset_bytes;
    rc = ws2812_buffer_init(&data->buffer, bytes);
    if (rc != 0) {
        return rc;
    }
    rc = init_spi(spi, data, bytes);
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
    uint8_t* output = data->buffer.bytes;
    for (size_t i = 0; i < count; ++i) {
        for (size_t channel = 0; channel < 3; ++channel) {
            const uint32_t encoded = spi_encode(ws2812_component(&pixels[i], cfg->order[channel]));
            *output++ = encoded >> 16;
            *output++ = encoded >> 8;
            *output++ = encoded;
        }
    }
    memset(output, 0, data->reset_bytes);
    spi_transaction_t tx = {
        .length = (count * 9 + data->reset_bytes) * 8,
        .tx_buffer = data->buffer.bytes,
    };
    int rc = spi_device_transmit(data->spi, &tx);
    xSemaphoreGive(data->buffer.mutex);
    return rc;
}

static const struct led_strip_driver_api ws2812_api = {
    .length = ws2812_length,
    .update_rgb = ws2812_update,
};

#define WS2812_DEFINE(inst, node)                                                                                      \
    static const struct ws2812_spi_config config_##inst = {                                                            \
        .common = WS2812_CONFIG(node),                                                                                 \
        .host = LWDT_PROP(node, spi_host),                                                                             \
        .spi_hz = LWDT_PROP(node, spi_hz),                                                                             \
    };                                                                                                                 \
    WS2812_REGISTER(inst, node, worldsemi_ws2812_spi, ws2812_init, &config_##inst)

LWDT_INST_FOREACH_STATUS_OKAY(worldsemi_ws2812_spi, WS2812_DEFINE)

#endif
