#include <string.h>

#include <esp_err.h>
#include <esp_log.h>

#include <drvfx/drivers/display.h>
#include <drvfx/drivers/i2c.h>
#include <lwdt/lwdt.h>

#include "lwdt_generated.h"

#ifdef LWDT_INST_FOREACH_STATUS_OKAY_solomon_ssd1306fb

static const char* TAG = "ssd1306";

struct ssd1306_config {
    const char* bus_name;
    uint16_t address;
    uint16_t width;
    uint16_t height;
};

struct ssd1306_data {
    const struct drvfx_device* bus;
    void* handle;
};

static int ssd1306_send(const struct drvfx_device* dev, const uint8_t* bytes, size_t size)
{
    const struct ssd1306_data* data = dev->data;
    return drvfx_i2c_transmit(data->bus, data->handle, bytes, size, pdMS_TO_TICKS(100));
}

static int ssd1306_set_blanked(const struct drvfx_device* dev, bool blanked)
{
    const uint8_t commands[] = { 0x00, blanked ? 0xae : 0xaf };
    return ssd1306_send(dev, commands, sizeof(commands));
}

static int ssd1306_get_capabilities(const struct drvfx_device* dev, struct display_capabilities* caps)
{
    const struct ssd1306_config* config = dev->config;
    if (caps == NULL) {
        return -EINVAL;
    }
    *caps = (struct display_capabilities) {
        .x_resolution = config->width,
        .y_resolution = config->height,
        .supported_pixel_formats = PIXEL_FORMAT_MONO01,
        .current_pixel_format = PIXEL_FORMAT_MONO01,
        .screen_info = SCREEN_INFO_MONO_VTILED,
    };
    return 0;
}

static int ssd1306_write(const struct drvfx_device* dev, uint16_t x, uint16_t y,
                         const struct display_buffer_descriptor* desc, const void* buf)
{
    const struct ssd1306_config* config = dev->config;
    if (desc == NULL || buf == NULL || desc->width == 0 || desc->height == 0 || desc->pitch < desc->width
        || (y % 8) != 0 || (desc->height % 8) != 0 || x + desc->width > config->width
        || y + desc->height > config->height) {
        return -EINVAL;
    }

    const size_t pages = desc->height / 8;
    if (desc->buf_size < (pages - 1) * desc->pitch + desc->width) {
        return -EINVAL;
    }

    const uint8_t* pixels = buf;
    uint8_t packet[129] = { 0x40 };
    for (size_t i = 0; i < pages; ++i) {
        const uint8_t page = y / 8 + i;
        const uint8_t commands[] = { 0x00, 0x21, x, x + desc->width - 1, 0x22, page, page };
        int err = ssd1306_send(dev, commands, sizeof(commands));
        if (err != 0) {
            return err;
        }
        memcpy(packet + 1, pixels + i * desc->pitch, desc->width);
        err = ssd1306_send(dev, packet, desc->width + 1);
        if (err != 0) {
            return err;
        }
    }
    return 0;
}

static int ssd1306_init(const struct drvfx_device* dev)
{
    const struct ssd1306_config* config = dev->config;
    struct ssd1306_data* data = dev->data;
    if (config->width == 0 || config->width > 128 || (config->height != 32 && config->height != 64)
        || (config->address != 0x3c && config->address != 0x3d)) {
        return -EINVAL;
    }

    data->bus = k_device_get_binding(config->bus_name);
    if (data->bus == NULL) {
        return -ENODEV;
    }

    const struct drvfx_i2c_device_config bus_config = {
        .device_address = config->address,
        .scl_speed_hz = 50000,
        .dev_addr_length = DRVFX_I2C_ADDR_BIT_LEN_7,
    };
    int err = drvfx_i2c_attach_device(data->bus, &bus_config, &data->handle);
    if (err != 0) {
        ESP_LOGE(TAG, "%s: attach bus=%s addr=0x%02x failed: %s", dev->name, config->bus_name,
                 (unsigned int)config->address, esp_err_to_name(err));
        return err;
    }

    /* Internal charge pump, horizontal addressing, normal display. */
    const uint8_t commands[] = {
        0x00,
        0xae,
        0xd5,
        0x80,
        0xa8,
        config->height - 1,
        0xd3,
        0x00,
        0x40,
        0x8d,
        0x14,
        0x20,
        0x00,
        0xa1,
        0xc8,
        0xda,
        config->height == 64 ? 0x12 : 0x02,
        0x81,
        0x7f,
        0xd9,
        0xf1,
        0xdb,
        0x40,
        0xa4,
        0xa6,
        0x2e,
    };
    err = ssd1306_send(dev, commands, sizeof(commands));
    if (err != 0) {
        ESP_LOGE(TAG, "%s: init transfer bus=%s addr=0x%02x failed: %s", dev->name, config->bus_name,
                 (unsigned int)config->address, esp_err_to_name(err));
        drvfx_i2c_detach_device(data->bus, data->handle);
        data->handle = NULL;
    }
    return err;
}

static const struct display_driver_api ssd1306_api = {
    .get_capabilities = ssd1306_get_capabilities,
    .write = ssd1306_write,
    .set_blanked = ssd1306_set_blanked,
};

/* The initialization transfer can block on the I2C ISR. Run it from app_main after FreeRTOS starts. */
#define SSD1306_DEFINE(inst, node_id)                                                                                  \
    static const struct ssd1306_config ssd1306_config_##inst = {                                                       \
        .bus_name = LWDT_LABEL(LWDT_PROP_NODE(node_id, bus)),                                                          \
        .address = LWDT_PROP_BY_IDX(node_id, reg, 0),                                                                  \
        .width = LWDT_PROP(node_id, width),                                                                            \
        .height = LWDT_PROP(node_id, height),                                                                          \
    };                                                                                                                 \
    static struct ssd1306_data ssd1306_data_##inst;                                                                    \
    static const char* const ssd1306_deps_##inst[] = { LWDT_LABEL(LWDT_PROP_NODE(node_id, bus)) };                     \
    DRVFX_DEVICE_DT_INST_DEFINE_WITH_DEPS(                                                                             \
        inst, solomon_ssd1306fb, LWDT_LABEL(node_id), ssd1306_init, &ssd1306_data_##inst, &ssd1306_config_##inst,      \
        APPLICATION, DRVFX_INIT_APPLICATION_MIDDLEWARE_PRIORITY, &ssd1306_api, ssd1306_deps_##inst, 1);

LWDT_INST_FOREACH_STATUS_OKAY(solomon_ssd1306fb, SSD1306_DEFINE)

#endif
