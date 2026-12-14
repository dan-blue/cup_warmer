// V4 sequence adapted from Waveshare EPD_2in13_V4.c; see THIRD_PARTY_NOTICES.md.
#include "epaper.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define PIN_DIN 23
#define PIN_CLK 18
#define PIN_CS 19
#define PIN_DC 20
#define PIN_RST 21
#define PIN_BUSY 22

static const char *TAG = "epaper";
static spi_device_handle_t panel;

static void delay_ms(unsigned ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms) + 1);
}

static esp_err_t transfer(int data, const uint8_t *bytes, size_t count)
{
    ESP_RETURN_ON_ERROR(gpio_set_level(PIN_DC, data), TAG, "DC");
    spi_transaction_t transaction = {.length = count * 8, .tx_buffer = bytes};
    return spi_device_transmit(panel, &transaction);
}

static esp_err_t command(uint8_t cmd, const uint8_t *data, size_t count)
{
    ESP_RETURN_ON_ERROR(transfer(0, &cmd, 1), TAG, "command 0x%02x", cmd);
    return count ? transfer(1, data, count) : ESP_OK;
}

static esp_err_t wait_ready(void)
{
    delay_ms(10); // Allow BUSY to assert after reset/update.
    const int64_t deadline = esp_timer_get_time() + 15000000;
    while (gpio_get_level(PIN_BUSY)) {
        if (esp_timer_get_time() >= deadline) {
            ESP_LOGE(TAG, "BUSY remained high for 15 seconds");
            return ESP_ERR_TIMEOUT;
        }
        delay_ms(10);
    }
    delay_ms(10);
    return ESP_OK;
}

static esp_err_t refresh(const uint8_t *image)
{
    ESP_RETURN_ON_ERROR(gpio_set_level(PIN_RST, 1), TAG, "reset high");
    delay_ms(20);
    ESP_RETURN_ON_ERROR(gpio_set_level(PIN_RST, 0), TAG, "reset low");
    esp_rom_delay_us(2000); // Short pulse for the HAT reset circuit.
    ESP_RETURN_ON_ERROR(gpio_set_level(PIN_RST, 1), TAG, "reset release");
    delay_ms(20);
    ESP_RETURN_ON_ERROR(wait_ready(), TAG, "hardware reset");
    ESP_RETURN_ON_ERROR(command(0x12, NULL, 0), TAG, "software reset");
    ESP_RETURN_ON_ERROR(wait_ready(), TAG, "software reset busy");
    const struct { uint8_t cmd, len, data[4]; } init[] = {
        {0x01, 3, {0xf9, 0x00, 0x00}}, // 250 gate lines
        {0x11, 1, {0x03}},             // Increment X, then Y
        {0x44, 2, {0x00, 0x0f}},       // 16 RAM bytes per row
        {0x45, 4, {0x00, 0x00, 0xf9, 0x00}},
        {0x4e, 1, {0x00}},
        {0x4f, 2, {0x00, 0x00}},
        {0x3c, 1, {0x05}},             // Border waveform
        {0x21, 2, {0x00, 0x80}},
        {0x18, 1, {0x80}},             // Internal temperature sensor
    };
    for (size_t i = 0; i < sizeof(init) / sizeof(init[0]); ++i)
        ESP_RETURN_ON_ERROR(command(init[i].cmd, init[i].data, init[i].len), TAG, "init");
    ESP_RETURN_ON_ERROR(wait_ready(), TAG, "initialization");
    ESP_RETURN_ON_ERROR(command(0x24, image, EPAPER_BUFFER_SIZE), TAG, "framebuffer");
    const uint8_t update = 0xf7;
    ESP_RETURN_ON_ERROR(command(0x22, &update, 1), TAG, "full refresh mode");
    ESP_RETURN_ON_ERROR(command(0x20, NULL, 0), TAG, "activate refresh");
    return wait_ready();
}

esp_err_t epaper_show(const uint8_t image[EPAPER_BUFFER_SIZE])
{
    if (!image) return ESP_ERR_INVALID_ARG;
    const gpio_config_t outputs = {
        .pin_bit_mask = (1ULL << PIN_DC) | (1ULL << PIN_RST),
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&outputs), TAG, "output pins");
    const gpio_config_t input = {
        .pin_bit_mask = 1ULL << PIN_BUSY, .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE, // Disconnected BUSY times out.
    };
    ESP_RETURN_ON_ERROR(gpio_config(&input), TAG, "BUSY pin");
    const spi_bus_config_t bus = {
        .mosi_io_num = PIN_DIN, .miso_io_num = -1, .sclk_io_num = PIN_CLK,
        .quadwp_io_num = -1, .quadhd_io_num = -1,
        .max_transfer_sz = EPAPER_BUFFER_SIZE,
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO), TAG, "SPI bus");
    const spi_device_interface_config_t device = {
        .clock_speed_hz = 1000000, .mode = 0,
        .spics_io_num = PIN_CS, .queue_size = 1,
    };
    esp_err_t err = spi_bus_add_device(SPI2_HOST, &device, &panel);
    if (err == ESP_OK) {
        err = refresh(image);
        // Attempt sleep even on failure, without continuously retrying refresh.
        const uint8_t sleep = 0x01;
        esp_err_t sleep_err = command(0x10, &sleep, 1);
        delay_ms(100);
        if (err == ESP_OK) err = sleep_err;
        spi_bus_remove_device(panel);
        panel = NULL;
    }
    spi_bus_free(SPI2_HOST);
    return err;
}
