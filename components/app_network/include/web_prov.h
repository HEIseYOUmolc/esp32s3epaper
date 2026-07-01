#pragma once

#include "esp_err.h"

typedef enum {
    WEB_PROV_CONNECT_FAILED = 0,
    WEB_PROV_CONNECT_SUCCESS,
} web_prov_connect_result_t;

/* 网页表单提交 Wi-Fi 凭据时调用的连接回调。 */
typedef web_prov_connect_result_t (*web_prov_connect_handler_t)(const char *ssid,
                                                                const char *password,
                                                                void *ctx);

/* 启动自带的 SoftAP HTTP 配网页面。 */
esp_err_t web_prov_start(web_prov_connect_handler_t connect_handler, void *ctx);

/* 停止自带的 SoftAP HTTP 配网页面。 */
void web_prov_stop(void);
