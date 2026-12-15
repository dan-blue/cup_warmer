#include "dashboard.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_check.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "nvs_flash.h"

#define HISTORY_SIZE 180
static const char *TAG = "dashboard";
static control_settings_t settings = {
    .base_kp = 8,
    .base_ki = 0.2f,
    .base_off_c = 88,
    .base_restart_c = 85,
    .heat = {.target = BASE_TARGET_MAX_C, .slope = 1, .offset = -20},
    .cool = {.target = 15, .slope = 1, .offset = 20},
};
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static unsigned next, count;
typedef struct {
    uint32_t seconds;
    control_sample_t sample;
} sample_t;
static sample_t history[HISTORY_SIZE];

control_settings_t dashboard_settings(void)
{
    portENTER_CRITICAL(&lock);
    control_settings_t copy = settings;
    portEXIT_CRITICAL(&lock);
    return copy;
}

void dashboard_sample(control_sample_t sample)
{
    sample_t entry = {esp_timer_get_time() / 1000000, sample};
    portENTER_CRITICAL(&lock);
    history[next] = entry;
    next = (next + 1) % HISTORY_SIZE;
    if (count < HISTORY_SIZE) ++count;
    portEXIT_CRITICAL(&lock);
}

bool dashboard_latest_sample(control_sample_t *sample)
{
    portENTER_CRITICAL(&lock);
    bool available = count > 0;
    if (available) *sample = history[(next + HISTORY_SIZE - 1) % HISTORY_SIZE].sample;
    portEXIT_CRITICAL(&lock);
    return available;
}

static esp_err_t page(httpd_req_t *req)
{
    extern const char html[] asm("_binary_dashboard_html_start");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, html);
}

static void format_temperature(char buf[16], float value)
{
    if (isfinite(value)) snprintf(buf, 16, "%.2f", value);
    else strcpy(buf, "null");
}

static esp_err_t status(httpd_req_t *req)
{
    // Only the HTTP task uses this copy. Release the lock before formatting or sending.
    static sample_t snapshot[HISTORY_SIZE];
    portENTER_CRITICAL(&lock);
    unsigned n = count, first = (next + HISTORY_SIZE - n) % HISTORY_SIZE;
    memcpy(snapshot, history, sizeof(history));
    control_settings_t g = settings;
    portEXIT_CRITICAL(&lock);
    const thermal_fit_t model = n ? snapshot[(first + n - 1) % HISTORY_SIZE].sample.thermal_fit :
                                   (thermal_fit_t){0};

    char buf[768];
    size_t used = snprintf(buf, sizeof(buf), "{\"uptime_s\":%lu,\"gains\":[%.9g,%.9g],\"base_off_c\":%.9g,\"base_restart_c\":%.9g,\"heat\":[%.9g,%.9g,%.9g],\"cool\":[%.9g,%.9g,%.9g],\"cooling\":%d,\"enabled\":%d,\"thermal_model\":{\"contact\":%.9g,\"loss\":%.9g,\"ambient_c\":%.1f,\"windows\":%u,\"fitted\":%d},\"samples\":[",
                           (unsigned long)(esp_timer_get_time() / 1000000),
                           g.base_kp, g.base_ki, g.base_off_c, g.base_restart_c,
                           g.heat.target, g.heat.slope, g.heat.offset, g.cool.target, g.cool.slope, g.cool.offset,
                           g.cooling, g.enabled,
                           model.contact, model.loss, THERMAL_AMBIENT_C, model.windows, model.fitted);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    for (unsigned i = 0; i < n; ++i) {
        const sample_t *entry = &snapshot[(first + i) % HISTORY_SIZE];
        const control_sample_t *s = &entry->sample;
        if (sizeof(buf) - used < 128) {
            if (httpd_resp_send_chunk(req, buf, used) != ESP_OK) return ESP_FAIL;
            used = 0;
        }
        const char *sep = i ? "," : "";
        char cup[16], base[16], estimated_cup[16], base_target[16];
        format_temperature(cup, s->cup);
        format_temperature(base, s->base);
        format_temperature(estimated_cup, s->estimated_cup);
        format_temperature(base_target, s->base_target);
        used += snprintf(buf + used, sizeof(buf) - used, "%s[%lu,%s,%s,%d,%d,%d,%s,%s]",
                         sep, (unsigned long)entry->seconds, cup, base, s->duty, s->tripped,
                         s->cooling, estimated_cup, base_target);
    }
    if (httpd_resp_send_chunk(req, buf, used) != ESP_OK ||
        httpd_resp_sendstr_chunk(req, "]}") != ESP_OK) return ESP_FAIL;
    return httpd_resp_send_chunk(req, NULL, 0);
}

static esp_err_t tune(httpd_req_t *req)
{
    char body[256], marker[4];
    if (httpd_req_get_hdr_value_str(req, "X-Cup-Warmer", marker, sizeof(marker)) != ESP_OK ||
        strcmp(marker, "1") || !req->content_len || req->content_len >= sizeof(body)) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid tuning request");
    }
    size_t received = 0;
    while (received < req->content_len) {
        int bytes = httpd_req_recv(req, body + received, req->content_len - received);
        if (bytes <= 0) return ESP_FAIL;
        received += bytes;
    }
    body[received] = 0;
    // This endpoint accepts base targets only. Reject stale cup-target forms.
    const float max[] = {80, 2, 90, 90, BASE_TARGET_MAX_C, 3, 60, BASE_TARGET_MAX_C, 3, 60, 1};
    const float min[] = {0, 0, 0.1f, 0, 0, 0.1f, -60, 0, 0.1f, -60, 0};
    enum { FIELD_COUNT = sizeof(max) / sizeof(max[0]) };
    float values[FIELD_COUNT];
    char *cursor = body;
    for (unsigned i = 0; i < FIELD_COUNT; ++i) {
        char *end;
        float value = strtof(cursor, &end);
        if (end == cursor || !isfinite(value) || value < min[i] || value > max[i] ||
            (i + 1 == FIELD_COUNT ? end != body + received : *end != ',')) {
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid base control settings");
        }
        values[i] = value;
        cursor = end + 1;
    }
    if (values[3] >= values[2] || (values[10] != 0 && values[10] != 1)) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid restart temperature or mode");
    }
    portENTER_CRITICAL(&lock);
    settings.base_kp = values[0];
    settings.base_ki = values[1];
    settings.base_off_c = values[2];
    settings.base_restart_c = values[3];
    settings.heat = (mode_settings_t){values[4], values[5], values[6]};
    settings.cool = (mode_settings_t){values[7], values[8], values[9]};
    settings.cooling = values[10] == 1;
    portEXIT_CRITICAL(&lock);
    return httpd_resp_sendstr(req, "OK");
}

static esp_err_t set_power(httpd_req_t *req)
{
    char marker[4], value;
    if (req->content_len != 1 ||
        httpd_req_get_hdr_value_str(req, "X-Cup-Warmer", marker, sizeof(marker)) != ESP_OK ||
        strcmp(marker, "1") != 0) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid power request");
    }
    if (httpd_req_recv(req, &value, 1) != 1) return ESP_FAIL;
    if (value != '0' && value != '1') {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid power state");
    }
    portENTER_CRITICAL(&lock);
    settings.enabled = value == '1';
    portEXIT_CRITICAL(&lock);
    return httpd_resp_sendstr(req, "OK");
}

static esp_timer_handle_t reconnect_timer;

static void connect_station(void *arg)
{
    esp_err_t err = esp_wifi_connect();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Wi-Fi connection request failed: %s", esp_err_to_name(err));
        esp_timer_start_once(reconnect_timer, 10000000);
    }
}

static void station_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == IP_EVENT) {
        const ip_event_got_ip_t *event = data;
        ESP_LOGI(TAG, "LAN dashboard: http://" IPSTR "/", IP2STR(&event->ip_info.ip));
    } else if (id == WIFI_EVENT_STA_START) {
        connect_station(NULL);
    } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *event = data;
        ESP_LOGW(TAG, "Router disconnected (reason %u); retrying in 10 s", event->reason);
        esp_timer_start_once(reconnect_timer, 10000000);
    }
}

static esp_err_t configure_station(void)
{
    wifi_config_t sta = {0};
    const size_t ssid_len = strlen(CONFIG_CUP_WARMER_WIFI_SSID);
    const size_t password_len = strlen(CONFIG_CUP_WARMER_WIFI_PASSWORD);
    ESP_RETURN_ON_FALSE(ssid_len <= sizeof(sta.sta.ssid) &&
                        password_len <= sizeof(sta.sta.password), ESP_ERR_INVALID_ARG,
                        TAG, "Router credentials exceed Wi-Fi length limits");
    memcpy(sta.sta.ssid, CONFIG_CUP_WARMER_WIFI_SSID, ssid_len);
    memcpy(sta.sta.password, CONFIG_CUP_WARMER_WIFI_PASSWORD, password_len);
    sta.sta.threshold.authmode = password_len ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    ESP_RETURN_ON_FALSE(esp_netif_create_default_wifi_sta(), ESP_ERR_NO_MEM, TAG, "STA interface");
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_APSTA), TAG, "AP and station mode");
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_STA, &sta), TAG, "router configuration");
    const esp_timer_create_args_t retry = {.callback = connect_station, .name = "wifi-retry"};
    ESP_RETURN_ON_ERROR(esp_timer_create(&retry, &reconnect_timer), TAG, "Wi-Fi retry timer");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, station_event, NULL),
                        TAG, "station events");
    return esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, station_event, NULL);
}

static esp_err_t start_network(void)
{
    ESP_RETURN_ON_ERROR(nvs_flash_init(), TAG, "NVS");
    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "network");
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), TAG, "event loop");
    esp_netif_t *netif = esp_netif_create_default_wifi_ap();
    ESP_RETURN_ON_FALSE(netif, ESP_ERR_NO_MEM, TAG, "AP interface");
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&init), TAG, "Wi-Fi");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), TAG, "Wi-Fi storage");
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_AP), TAG, "AP mode");
    wifi_config_t ap = {.ap = {.ssid = "Cup-Warmer", .channel = 1, .max_connection = 3,
                               .authmode = WIFI_AUTH_OPEN}};
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_AP, &ap), TAG, "AP configuration");
    if (CONFIG_CUP_WARMER_WIFI_SSID[0] && configure_station() != ESP_OK) {
        ESP_LOGW(TAG, "Router setup failed; using direct Wi-Fi");
        ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_AP), TAG, "restore AP mode");
    }
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "AP start");
    httpd_handle_t server = NULL;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 6144;
    config.lru_purge_enable = true;
    ESP_RETURN_ON_ERROR(httpd_start(&server, &config), TAG, "HTTP server");
    const httpd_uri_t routes[] = {
        {.uri = "/", .method = HTTP_GET, .handler = page},
        {.uri = "/status", .method = HTTP_GET, .handler = status},
        {.uri = "/tune", .method = HTTP_POST, .handler = tune},
        {.uri = "/power", .method = HTTP_POST, .handler = set_power},
    };
    for (unsigned i = 0; i < sizeof(routes) / sizeof(routes[0]); ++i) {
        ESP_RETURN_ON_ERROR(httpd_register_uri_handler(server, &routes[i]), TAG, "HTTP route");
    }
    esp_netif_ip_info_t ip;
    ESP_RETURN_ON_ERROR(esp_netif_get_ip_info(netif, &ip), TAG, "AP address");
    ESP_LOGI(TAG, "Join the open Cup-Warmer network and open http://" IPSTR "/", IP2STR(&ip.ip));
    return ESP_OK;
}

void dashboard_start(void)
{
    esp_err_t err = start_network();
    if (err != ESP_OK) ESP_LOGW(TAG, "Dashboard unavailable: %s", esp_err_to_name(err));
}
