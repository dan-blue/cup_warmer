#include "temperature.h"
#include "ds18b20.h"
#include "onewire_bus.h"
#include "sdkconfig.h"
#include "esp_log.h"
#include <inttypes.h>
#include <math.h>
#include <stdbool.h>

static onewire_bus_handle_t bus;
static ds18b20_device_handle_t probes[8];
static size_t count;
static const char *TAG = "temperature";

esp_err_t temperature_init(void)
{
    if (bus) {
        return ESP_OK;
    }
#ifdef CONFIG_CUP_WARMER_PROBE_ORIGINAL
    const onewire_bus_config_t pins = { .bus_gpio_num = 8 };
#else
    const onewire_bus_config_t pins = { .bus_gpio_num = 1 };
#endif
    const onewire_bus_rmt_config_t rmt = { .max_rx_bytes = 10 };
    return onewire_new_bus_rmt(&pins, &rmt, &bus);
}

static esp_err_t discover_probes(void)
{
    onewire_device_iter_handle_t iter;
    esp_err_t err = onewire_new_device_iter(bus, &iter);
    if (err != ESP_OK) {
        return err;
    }
    const ds18b20_config_t config = {};
    onewire_device_t device;
    while ((err = onewire_device_iter_get_next(iter, &device)) == ESP_OK) {
        if (count == sizeof(probes) / sizeof(probes[0])) {
            ESP_LOGW(TAG, "Probe capacity reached (%u)", (unsigned)count);
            break;
        }
        err = ds18b20_new_device_from_enumeration(&device, &config, &probes[count]);
        if (err == ESP_ERR_NOT_SUPPORTED) {
            continue;
        }
        if (err != ESP_OK) {
            break;
        }
        ++count;
    }
    onewire_del_device_iter(iter);
    if (err == ESP_ERR_NOT_FOUND && count) {
        return ESP_OK;
    }
    if (err != ESP_OK) {
        while (count) {
            ds18b20_del_device(probes[--count]);
        }
    }
    return err;
}

esp_err_t temperature_read_pair(uint64_t cup_address, uint64_t peltier_address,
                                float *cup_c, float *peltier_c)
{
    if (!cup_c || !peltier_c || cup_address == peltier_address) {
        return ESP_ERR_INVALID_ARG;
    }
    *cup_c = NAN;
    *peltier_c = NAN;
    if (!bus) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!count) {
        esp_err_t discovery = discover_probes();
        if (discovery != ESP_OK) {
            return discovery;
        }
    }
    esp_err_t err = ds18b20_trigger_temperature_conversion_for_all(bus);
    if (err != ESP_OK) {
        return err;
    }
    static unsigned incomplete_polls;
    esp_err_t result = ESP_OK;
    for (size_t i = 0; i < count; ++i) {
        onewire_device_address_t address;
        ds18b20_get_device_address(probes[i], &address);
        float celsius;
        err = ds18b20_get_temperature(probes[i], &celsius);
        if (err == ESP_OK) {
            if (address == cup_address) {
                *cup_c = celsius;
            } else if (address == peltier_address) {
                *peltier_c = celsius;
            }
            ESP_LOGI(TAG, "%016" PRIX64 " %.2f °C", address, celsius);
        } else {
            if (address == peltier_address) result = err;
            ESP_LOGW(TAG, "%016" PRIX64 " read failed: %s", address, esp_err_to_name(err));
        }
    }
    if (isfinite(*cup_c) && isfinite(*peltier_c)) {
        incomplete_polls = 0;
    } else if (++incomplete_polls >= 30) {
        // Discover a probe plugged in after startup.
        while (count) ds18b20_del_device(probes[--count]);
        incomplete_polls = 0;
    }
    if (result != ESP_OK) return result;
    return isfinite(*peltier_c) ? ESP_OK : ESP_ERR_NOT_FOUND;
}
