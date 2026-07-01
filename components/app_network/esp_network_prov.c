#include <stdbool.h>
#include <stdio.h>

#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "network_provisioning/manager.h"
#include "network_provisioning/scheme_softap.h"
#include "qrcode.h"

#if CONFIG_APP_NETWORK_MODE_PROV_BLE
#include "network_provisioning/scheme_ble.h"
#endif

#include "esp_network_prov.h"

static const char *TAG = "esp_network_prov";

static bool s_event_handler_registered;

/* 记录官方配网生命周期事件，并在结束时释放 manager。 */
static void network_prov_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    (void)arg;
    (void)event_base;

    switch (event_id) {
    case NETWORK_PROV_START:
        ESP_LOGI(TAG, "Official network provisioning started");
        break;
    case NETWORK_PROV_WIFI_CRED_RECV: {
        wifi_sta_config_t *wifi_sta_cfg = (wifi_sta_config_t *)event_data;
        ESP_LOGI(TAG, "Received Wi-Fi credentials for SSID: %s", (const char *)wifi_sta_cfg->ssid);
        break;
    }
    case NETWORK_PROV_WIFI_CRED_FAIL: {
        network_prov_wifi_sta_fail_reason_t *reason = (network_prov_wifi_sta_fail_reason_t *)event_data;
        ESP_LOGE(TAG, "Provisioning failed: %s",
                 (*reason == NETWORK_PROV_WIFI_STA_AUTH_ERROR) ? "auth error" : "AP not found");
        break;
    }
    case NETWORK_PROV_WIFI_CRED_SUCCESS:
        ESP_LOGI(TAG, "Provisioning credentials accepted");
        break;
    case NETWORK_PROV_END:
        ESP_LOGI(TAG, "Official network provisioning ended");
        network_prov_mgr_deinit();
        break;
    default:
        break;
    }
}

/* 本次启动过程中只注册一次官方配网事件处理函数。 */
static esp_err_t register_event_handler_once(void)
{
    if (s_event_handler_registered) {
        return ESP_OK;
    }

    ESP_RETURN_ON_ERROR(esp_event_handler_register(NETWORK_PROV_EVENT,
                                                   ESP_EVENT_ANY_ID,
                                                   network_prov_event_handler,
                                                   NULL),
                        TAG,
                        "Failed to register provisioning event handler");
    s_event_handler_registered = true;
    return ESP_OK;
}

/* 使用 security1 和配置的 PoP 启动官方配网。 */
/* 返回当前官方配网模式对应的二维码 transport 字段。 */
static const char *get_transport_name(void)
{
#if CONFIG_APP_NETWORK_MODE_PROV_BLE
    return "ble";
#else
    return "softap";
#endif
}

/* 在串口 monitor 中打印 Espressif Provisioning App 可扫描的二维码。 */
static void print_provisioning_qrcode(const char *service_name, const char *pop)
{
    char payload[160] = {0};
    esp_qrcode_config_t qrcode_config = ESP_QRCODE_CONFIG_DEFAULT();

    snprintf(payload, sizeof(payload),
             "{\"ver\":\"v1\",\"name\":\"%s\",\"pop\":\"%s\",\"transport\":\"%s\",\"network\":\"wifi\"}",
             service_name,
             pop,
             get_transport_name());

    ESP_LOGI(TAG, "Provisioning payload: %s", payload);
    ESP_LOGI(TAG, "Scan this QR code with the ESP Provisioning app:");
    esp_qrcode_generate(&qrcode_config, payload);
}

static esp_err_t start_with_security1(const char *service_name, const char *service_key)
{
    const char *pop = CONFIG_APP_PROV_POP;
    const void *security_params = (const void *)pop;
    const char *resolved_service_key = (service_key != NULL && service_key[0] != '\0') ? service_key : NULL;

    ESP_RETURN_ON_ERROR(register_event_handler_once(), TAG, "Failed to prepare provisioning event handler");

    ESP_LOGI(TAG, "Provisioning service name: %s", service_name);
    ESP_LOGI(TAG, "Provisioning PoP: %s", pop);
    print_provisioning_qrcode(service_name, pop);

    return network_prov_mgr_start_provisioning(NETWORK_PROV_SECURITY_1,
                                               security_params,
                                               service_name,
                                               resolved_service_key);
}

/* 配置并启动官方 SoftAP 配网传输。 */
esp_err_t esp_network_prov_start_softap(const char *service_name, const char *service_key)
{
    network_prov_mgr_config_t config = {
        .scheme = network_prov_scheme_softap,
    };

    ESP_RETURN_ON_ERROR(network_prov_mgr_init(config), TAG, "Failed to init official SoftAP provisioning");
    ESP_LOGI(TAG, "Starting official SoftAP provisioning");
    return start_with_security1(service_name, service_key);
}

/* 在启用 BLE 模式时，配置并启动官方 BLE 配网传输。 */
esp_err_t esp_network_prov_start_ble(const char *service_name)
{
#if CONFIG_APP_NETWORK_MODE_PROV_BLE
    network_prov_mgr_config_t config = {
        .scheme = network_prov_scheme_ble,
    };

    ESP_RETURN_ON_ERROR(network_prov_mgr_init(config), TAG, "Failed to init official BLE provisioning");
    ESP_LOGI(TAG, "Starting official BLE provisioning");
    return start_with_security1(service_name, NULL);
#else
    (void)service_name;
    ESP_LOGE(TAG, "BLE provisioning was not enabled in menuconfig");
    return ESP_ERR_NOT_SUPPORTED;
#endif
}
