#pragma once

#include "esp_err.h"

/* 通过 SoftAP 启动官方 network_provisioning。 */
esp_err_t esp_network_prov_start_softap(const char *service_name, const char *service_key);

/* 通过 BLE 启动官方 network_provisioning。 */
esp_err_t esp_network_prov_start_ble(const char *service_name);
