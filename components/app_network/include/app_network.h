#pragma once

#include "esp_err.h"

/* 启动 Wi-Fi；缺少凭据时先进入配网流程。 */
esp_err_t app_network_start_and_wait(void);
