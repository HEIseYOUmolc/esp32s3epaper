#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "app_network.h"
#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "esp_network_prov.h"
#include "web_prov.h"

static const char *TAG = "app_network";

#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT      BIT1
#define WIFI_FORM_FAIL_BIT BIT2

#define WEB_PROV_CONNECT_WAIT_MS 20000
#define WEB_PROV_SUCCESS_VISIBLE_MS 3000

static EventGroupHandle_t s_wifi_event_group;
static bool s_wifi_reconnect_enabled;
static bool s_web_prov_active;
static int s_wifi_retry_count;

/* 初始化 NVS，并在分区被擦除或版本不兼容时自动重建。 */
static esp_err_t init_nvs(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    return ret;
}

/* 使用配置前缀和 STA MAC 后 3 字节生成稳定的配网服务名。 */
static void get_device_service_name(char *service_name, size_t max)
{
    uint8_t mac[6] = {0};
    ESP_ERROR_CHECK(esp_wifi_get_mac(WIFI_IF_STA, mac));
    snprintf(service_name, max, "%s%02X%02X%02X",
             CONFIG_APP_PROV_SERVICE_PREFIX, mac[3], mac[4], mac[5]);
}

/* 保存 STA 凭据到 Wi-Fi Flash 存储，并发起一次连接。 */
static esp_err_t apply_sta_credentials(const char *ssid, const char *password)
{
    wifi_config_t wifi_config = {0};
    size_t ssid_len = strlen(ssid);
    size_t password_len = strlen(password);

    if (ssid_len == 0 || ssid_len > sizeof(wifi_config.sta.ssid) ||
        password_len > sizeof(wifi_config.sta.password)) {
        return ESP_ERR_INVALID_ARG;
    }

    memcpy(wifi_config.sta.ssid, ssid, ssid_len);
    memcpy(wifi_config.sta.password, password, password_len);
    wifi_config.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    wifi_config.sta.threshold.authmode = WIFI_AUTH_OPEN;

    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_STA, &wifi_config), TAG, "保存 Wi-Fi 配置失败");

    ESP_LOGI(TAG, "Connecting to Wi-Fi SSID: %s", ssid);
    xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT | WIFI_FORM_FAIL_BIT);
    esp_wifi_disconnect();
    s_wifi_retry_count = 0;
    s_wifi_reconnect_enabled = true;
    return esp_wifi_connect();
}

/* 把网页表单提交的 SSID/密码接入统一的 Wi-Fi 连接状态机。 */
static web_prov_connect_result_t web_prov_connect(const char *ssid, const char *password, void *ctx)
{
    (void)ctx;

    esp_err_t ret = apply_sta_credentials(ssid, password);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "启动 Wi-Fi 连接失败: %s", esp_err_to_name(ret));
        return WEB_PROV_CONNECT_FAILED;
    }

    EventBits_t bits = xEventGroupWaitBits(s_wifi_event_group,
                                           WIFI_CONNECTED_BIT | WIFI_FORM_FAIL_BIT,
                                           pdFALSE,
                                           pdFALSE,
                                           pdMS_TO_TICKS(WEB_PROV_CONNECT_WAIT_MS));

    return (bits & WIFI_CONNECTED_BIT) ? WEB_PROV_CONNECT_SUCCESS : WEB_PROV_CONNECT_FAILED;
}

/* 已保存 Wi-Fi 凭据时，直接启动普通 STA 模式。 */
static void wifi_start_sta(void)
{
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
}

/* 停止已启动的 Wi-Fi，未启动时也按成功处理。 */
static esp_err_t wifi_stop_if_started(void)
{
    esp_err_t ret = esp_wifi_stop();
    if (ret == ESP_ERR_WIFI_NOT_STARTED) {
        return ESP_OK;
    }
    return ret;
}

/* 启动自带的 SoftAP + HTTP 网页表单配网模式。 */
static esp_err_t start_web_provisioning(void)
{
    char service_name[32] = {0};
    const char *service_key = CONFIG_APP_PROV_SERVICE_KEY;
    wifi_config_t ap_config = {
        .ap = {
            .channel = 1,
            .max_connection = 4,
            .authmode = WIFI_AUTH_OPEN,
        },
    };

    get_device_service_name(service_name, sizeof(service_name));
    size_t service_name_len = strlen(service_name);
    size_t service_key_len = strlen(service_key);

    if (service_name_len > sizeof(ap_config.ap.ssid) ||
        service_key_len > sizeof(ap_config.ap.password)) {
        ESP_LOGE(TAG, "SoftAP SSID 或密码太长");
        return ESP_ERR_INVALID_ARG;
    }

    if (service_key_len > 0 && service_key_len < 8) {
        ESP_LOGE(TAG, "SoftAP 密码为空或至少 8 个字符");
        return ESP_ERR_INVALID_ARG;
    }

    memcpy(ap_config.ap.ssid, service_name, service_name_len);
    ap_config.ap.ssid_len = (uint8_t)service_name_len;

    if (service_key_len > 0) {
        memcpy(ap_config.ap.password, service_key, service_key_len);
        ap_config.ap.authmode = WIFI_AUTH_WPA_WPA2_PSK;
    }

    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_APSTA), TAG, "设置 APSTA 模式失败");
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_AP, &ap_config), TAG, "配置 SoftAP 失败");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "启动 Wi-Fi 失败");
    ESP_RETURN_ON_ERROR(web_prov_start(web_prov_connect, NULL), TAG, "启动网页配网服务失败");

    s_web_prov_active = true;
    s_wifi_reconnect_enabled = false;

    ESP_LOGI(TAG, "Web provisioning SoftAP SSID: %s", service_name);
    if (service_key_len > 0) {
        ESP_LOGI(TAG, "Web provisioning SoftAP password: %s", service_key);
    }
    ESP_LOGI(TAG, "Open http://192.168.4.1/ in a browser to configure Wi-Fi");

    return ESP_OK;
}

/* 启动 Espressif 官方 network_provisioning 的 SoftAP 配网模式。 */
static esp_err_t start_official_softap_provisioning(void)
{
    char service_name[32] = {0};

    get_device_service_name(service_name, sizeof(service_name));
    s_web_prov_active = false;
    s_wifi_reconnect_enabled = false;

    ESP_LOGI(TAG, "No stored Wi-Fi credentials, starting official SoftAP provisioning");
    return esp_network_prov_start_softap(service_name, CONFIG_APP_PROV_SERVICE_KEY);
}

/* 启动 Espressif 官方 network_provisioning 的 BLE 配网模式。 */
static esp_err_t start_official_ble_provisioning(void)
{
    char service_name[32] = {0};

    get_device_service_name(service_name, sizeof(service_name));
    s_web_prov_active = false;
    s_wifi_reconnect_enabled = false;

    ESP_LOGI(TAG, "No stored Wi-Fi credentials, starting official BLE provisioning");
    return esp_network_prov_start_ble(service_name);
}

/* 根据 menuconfig 选择的模式分发到对应的配网后端。 */
static esp_err_t start_configured_provisioning(void)
{
#if CONFIG_APP_NETWORK_MODE_WEB_HTTP
    ESP_LOGI(TAG, "No stored Wi-Fi credentials, starting web HTTP provisioning");
    return start_web_provisioning();
#elif CONFIG_APP_NETWORK_MODE_PROV_SOFTAP
    return start_official_softap_provisioning();
#elif CONFIG_APP_NETWORK_MODE_PROV_BLE
    return start_official_ble_provisioning();
#else
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

/* 清除失效的旧 Wi-Fi 凭据，并重新进入当前配置的配网模式。 */
static esp_err_t reset_credentials_and_reprovision(void)
{
    s_wifi_reconnect_enabled = false;
    s_wifi_retry_count = 0;
    s_web_prov_active = false;
    xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT | WIFI_FAIL_BIT | WIFI_FORM_FAIL_BIT);

    esp_err_t ret = esp_wifi_disconnect();
    if (ret != ESP_OK && ret != ESP_ERR_WIFI_NOT_CONNECT) {
        ESP_LOGW(TAG, "重新配网前断开 Wi-Fi 失败: %s", esp_err_to_name(ret));
    }

    ESP_RETURN_ON_ERROR(wifi_stop_if_started(), TAG, "重新配网前停止 Wi-Fi 失败");
    ESP_RETURN_ON_ERROR(esp_wifi_restore(), TAG, "清除已保存 Wi-Fi 凭据失败");

    ESP_LOGW(TAG, "Stored Wi-Fi credentials were cleared, starting provisioning again");
    return start_configured_provisioning();
}

/* 处理 Wi-Fi/IP 事件，并通过事件组通知连接进度。 */
static void app_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    (void)arg;

    if (event_base == WIFI_EVENT) {
        switch (event_id) {
        case WIFI_EVENT_STA_START:
            if (s_wifi_reconnect_enabled) {
                esp_wifi_connect();
            }
            break;
        case WIFI_EVENT_STA_DISCONNECTED: {
            wifi_event_sta_disconnected_t *event = (wifi_event_sta_disconnected_t *)event_data;
            uint8_t reason = (event != NULL) ? event->reason : 0;
            if (s_wifi_reconnect_enabled) {
                if (s_wifi_retry_count < CONFIG_APP_PROV_CONNECTION_ATTEMPTS) {
                    ++s_wifi_retry_count;
                    ESP_LOGW(TAG, "Wi-Fi disconnected, reason=%d, retrying (%d/%d)",
                             reason, s_wifi_retry_count, CONFIG_APP_PROV_CONNECTION_ATTEMPTS);
                    esp_wifi_connect();
                } else {
                    ESP_LOGE(TAG, "Wi-Fi connection failed after %d attempt(s), last reason=%d",
                             s_wifi_retry_count, reason);
                    s_wifi_reconnect_enabled = false;
                    s_wifi_retry_count = 0;
                    if (!s_web_prov_active) {
                        xEventGroupSetBits(s_wifi_event_group, WIFI_FAIL_BIT);
                    } else {
                        xEventGroupSetBits(s_wifi_event_group, WIFI_FORM_FAIL_BIT);
                        ESP_LOGI(TAG, "Keep http://192.168.4.1/ open and submit credentials again");
                    }
                }
            }
            break;
        }
        case WIFI_EVENT_AP_STACONNECTED:
            ESP_LOGI(TAG, "Provisioning client connected to SoftAP");
            break;
        case WIFI_EVENT_AP_STADISCONNECTED:
            ESP_LOGI(TAG, "Provisioning client disconnected from SoftAP");
            break;
        default:
            break;
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        ESP_LOGI(TAG, "Got IPv4 address: " IPSTR, IP2STR(&event->ip_info.ip));
        s_wifi_reconnect_enabled = true;
        s_wifi_retry_count = 0;
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

/* 初始化网络；无凭据时先配网，并阻塞等待 Wi-Fi 就绪。 */
esp_err_t app_network_start_and_wait(void)
{
    ESP_ERROR_CHECK(init_nvs());
    ESP_ERROR_CHECK(esp_netif_init());

    esp_err_t ret = esp_event_loop_create_default();
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
        return ret;
    }

    s_wifi_event_group = xEventGroupCreate();
    if (s_wifi_event_group == NULL) {
        return ESP_ERR_NO_MEM;
    }

    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, app_event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, app_event_handler, NULL));

    esp_netif_create_default_wifi_sta();
#if CONFIG_APP_NETWORK_MODE_WEB_HTTP
    esp_netif_create_default_wifi_ap();
#endif

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_FLASH));

#if CONFIG_APP_PROV_RESET_ON_BOOT
    ESP_LOGW(TAG, "Resetting stored Wi-Fi credentials");
    ESP_ERROR_CHECK(esp_wifi_restore());
#endif

    wifi_config_t saved_sta_config = {0};
    ESP_ERROR_CHECK(esp_wifi_get_config(WIFI_IF_STA, &saved_sta_config));

    if (saved_sta_config.sta.ssid[0] != '\0') {
        ESP_LOGI(TAG, "Stored Wi-Fi credentials found, starting Wi-Fi STA");
        s_wifi_reconnect_enabled = true;
        wifi_start_sta();
    } else {
        ESP_RETURN_ON_ERROR(start_configured_provisioning(), TAG, "启动配网失败");
    }

    while (true) {
        EventBits_t bits = xEventGroupWaitBits(s_wifi_event_group,
                                               WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
                                               pdFALSE,
                                               pdFALSE,
                                               portMAX_DELAY);

        if (bits & WIFI_CONNECTED_BIT) {
            if (s_web_prov_active) {
                vTaskDelay(pdMS_TO_TICKS(WEB_PROV_SUCCESS_VISIBLE_MS));
                web_prov_stop();
                ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
                s_web_prov_active = false;
            }
            ESP_LOGI(TAG, "Network ready");
            return ESP_OK;
        }

        if (bits & WIFI_FAIL_BIT) {
            ESP_RETURN_ON_ERROR(reset_credentials_and_reprovision(), TAG, "重新进入配网失败");
        }
    }
}
