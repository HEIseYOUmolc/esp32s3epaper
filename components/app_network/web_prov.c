#include <stdbool.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_check.h"
#include "esp_err.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "web_prov.h"

static const char *TAG = "web_prov";

#define WEB_PROV_FORM_MAX_LEN 512
#define WEB_PROV_HTML_MAX_LEN 6144
#define WEB_PROV_SCAN_MAX_APS 16

static httpd_handle_t s_http_server;
static web_prov_connect_handler_t s_connect_handler;
static void *s_connect_ctx;

/* 追加格式化 HTML，并保证共享页面缓冲区以空字符结尾。 */
static void append_html(char *html, size_t html_size, size_t *offset, const char *format, ...)
{
    if (*offset >= html_size) {
        return;
    }

    va_list args;
    va_start(args, format);
    int written = vsnprintf(html + *offset, html_size - *offset, format, args);
    va_end(args);

    if (written < 0) {
        return;
    }

    size_t available = html_size - *offset;
    if ((size_t)written >= available) {
        *offset = html_size - 1;
    } else {
        *offset += (size_t)written;
    }
}

/* 将扫描到的 SSID 写入 HTML 属性或正文前进行转义。 */
static void html_escape(const char *src, char *dst, size_t dst_size)
{
    size_t di = 0;

    if (dst_size == 0) {
        return;
    }

    for (size_t si = 0; src[si] != '\0' && di + 1 < dst_size; ++si) {
        const char *replacement = NULL;

        switch (src[si]) {
        case '&':
            replacement = "&amp;";
            break;
        case '<':
            replacement = "&lt;";
            break;
        case '>':
            replacement = "&gt;";
            break;
        case '"':
            replacement = "&quot;";
            break;
        case '\'':
            replacement = "&#39;";
            break;
        default:
            break;
        }

        if (replacement != NULL) {
            size_t replacement_len = strlen(replacement);
            if (di + replacement_len >= dst_size) {
                break;
            }
            memcpy(dst + di, replacement, replacement_len);
            di += replacement_len;
        } else {
            dst[di++] = src[si];
        }
    }

    dst[di] = '\0';
}

/* 转换表单百分号编码中的单个十六进制字符。 */
static int hex_to_int(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}

/* 将 application/x-www-form-urlencoded 字段内容解码为普通文本。 */
static void url_decode_form_value(const char *src, char *dst, size_t dst_size)
{
    size_t di = 0;

    if (dst_size == 0) {
        return;
    }

    for (size_t si = 0; src[si] != '\0' && di + 1 < dst_size; ++si) {
        if (src[si] == '+') {
            dst[di++] = ' ';
        } else if (src[si] == '%' && src[si + 1] != '\0' && src[si + 2] != '\0') {
            int hi = hex_to_int(src[si + 1]);
            int lo = hex_to_int(src[si + 2]);
            if (hi >= 0 && lo >= 0) {
                dst[di++] = (char)((hi << 4) | lo);
                si += 2;
            }
        } else {
            dst[di++] = src[si];
        }
    }

    dst[di] = '\0';
}

/* 从提交的 HTML 表单正文中提取并解码指定字段。 */
static bool form_get_value(const char *body, const char *key, char *out, size_t out_size)
{
    size_t key_len = strlen(key);
    const char *field = body;

    while (*field != '\0') {
        const char *eq = strchr(field, '=');
        const char *amp = strchr(field, '&');
        if (amp == NULL) {
            amp = field + strlen(field);
        }

        if (eq != NULL && eq < amp &&
            (size_t)(eq - field) == key_len &&
            strncmp(field, key, key_len) == 0) {
            char encoded_value[WEB_PROV_FORM_MAX_LEN] = {0};
            size_t value_len = (size_t)(amp - eq - 1);

            if (value_len >= sizeof(encoded_value)) {
                value_len = sizeof(encoded_value) - 1;
            }
            memcpy(encoded_value, eq + 1, value_len);
            url_decode_form_value(encoded_value, out, out_size);
            return true;
        }

        field = (*amp == '&') ? amp + 1 : amp;
    }

    return false;
}

/* 执行阻塞式 Wi-Fi 扫描，为设置页面返回附近 AP 列表。 */
static uint16_t scan_wifi_networks(wifi_ap_record_t *records, uint16_t max_records)
{
    wifi_scan_config_t scan_config = {
        .ssid = NULL,
        .bssid = NULL,
        .channel = 0,
        .show_hidden = false,
    };
    uint16_t record_count = max_records;

    esp_err_t ret = esp_wifi_scan_start(&scan_config, true);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "Wi-Fi scan failed: %s", esp_err_to_name(ret));
        return 0;
    }

    ret = esp_wifi_scan_get_ap_records(&record_count, records);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "Failed to read Wi-Fi scan results: %s", esp_err_to_name(ret));
        return 0;
    }

    return record_count;
}

/* 将 RSSI 映射为网页 UI 使用的 1-4 档信号强度。 */
static int wifi_signal_level(int8_t rssi)
{
    if (rssi >= -55) {
        return 4;
    }
    if (rssi >= -67) {
        return 3;
    }
    if (rssi >= -80) {
        return 2;
    }
    return 1;
}

/* 从 esp_http_server 读取完整 POST 正文到受限缓冲区。 */
static esp_err_t read_form_body(httpd_req_t *req, char *body, size_t body_size)
{
    size_t remaining = req->content_len;
    size_t received = 0;

    if (req->content_len == 0 || req->content_len >= body_size) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Invalid form body");
        return ESP_FAIL;
    }

    while (remaining > 0) {
        int ret = httpd_req_recv(req, body + received, remaining);
        if (ret <= 0) {
            if (ret == HTTPD_SOCK_ERR_TIMEOUT) {
                continue;
            }
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Failed to read form body");
            return ESP_FAIL;
        }
        received += (size_t)ret;
        remaining -= (size_t)ret;
    }

    body[received] = '\0';
    return ESP_OK;
}

/* 渲染 Wi-Fi 设置页面和最新的附近网络列表。 */
static esp_err_t root_get_handler(httpd_req_t *req)
{
    wifi_ap_record_t records[WEB_PROV_SCAN_MAX_APS] = {0};
    uint16_t record_count = scan_wifi_networks(records, WEB_PROV_SCAN_MAX_APS);
    char *html = calloc(1, WEB_PROV_HTML_MAX_LEN);
    size_t offset = 0;

    if (html == NULL) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "No memory for Wi-Fi setup page");
        return ESP_ERR_NO_MEM;
    }

    append_html(html, WEB_PROV_HTML_MAX_LEN, &offset,
                "<!doctype html><html><head><meta charset=\"utf-8\">"
                "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
                "<title>ESP32 Wi-Fi Setup</title>"
                "<style>"
                "body{font-family:system-ui,-apple-system,Segoe UI,sans-serif;margin:0;background:#f5f7fb;color:#172033;}"
                "main{max-width:460px;margin:40px auto;padding:0 20px;}"
                "section{background:#fff;border:1px solid #d9e0ea;border-radius:8px;padding:24px;box-shadow:0 8px 30px #0001;}"
                "h1{font-size:22px;margin:0 0 8px;}p{margin:0 0 18px;color:#526071;line-height:1.45;}"
                "label{display:block;margin:14px 0 6px;font-weight:600;}"
                "input{box-sizing:border-box;width:100%;height:42px;border:1px solid #b8c2d1;border-radius:6px;padding:0 12px;font-size:16px;background:#fff;}"
                ".hint{font-size:13px;color:#6b7688;margin:10px 0 8px;}"
                ".networks{display:grid;gap:8px;margin:0 0 4px;}"
                ".network{display:flex;align-items:center;justify-content:space-between;width:100%;min-height:40px;border:1px solid #d2dae6;border-radius:6px;background:#f9fbff;color:#172033;text-align:left;padding:8px 10px;font-size:15px;}"
                ".ssid{overflow:hidden;text-overflow:ellipsis;white-space:nowrap;padding-right:10px;}"
                ".meta{display:flex;align-items:center;gap:8px;flex:0 0 auto;color:#111;}"
                ".wifi{position:relative;display:inline-block;width:26px;height:20px;}"
                ".wifi span{position:absolute;left:50%;transform:translateX(-50%);border-top:4px solid #111;border-radius:999px;}"
                ".wifi .a3{top:1px;width:26px;height:20px;}"
                ".wifi .a2{top:7px;width:18px;height:14px;}"
                ".wifi .a1{top:13px;width:10px;height:8px;}"
                ".wifi .dot{top:17px;width:5px;height:5px;border:0;border-radius:50%;background:#111;}"
                ".wifi.l1 .a1,.wifi.l1 .a2,.wifi.l1 .a3,.wifi.l2 .a2,.wifi.l2 .a3,.wifi.l3 .a3{border-top-color:#c5cad2;}"
                ".lock{font-size:15px;line-height:1;}"
                "button[type=submit]{width:100%;height:44px;margin-top:20px;border:0;border-radius:6px;background:#1463ff;color:#fff;font-size:16px;font-weight:700;}"
                "</style></head><body><main><section>"
                "<h1>ESP32 Wi-Fi Setup</h1>");

    if (record_count > 0) {
        append_html(html, WEB_PROV_HTML_MAX_LEN, &offset,
                    "<p>Select a nearby Wi-Fi network or enter a hidden SSID manually.</p>");
    } else {
        append_html(html, WEB_PROV_HTML_MAX_LEN, &offset,
                    "<p>No Wi-Fi networks were found. Enter the SSID manually or refresh this page.</p>");
    }

    append_html(html, WEB_PROV_HTML_MAX_LEN, &offset,
                "<form method=\"post\" action=\"/provision\">"
                "<label for=\"ssid\">Wi-Fi Name</label>"
                "<input id=\"ssid\" name=\"ssid\" maxlength=\"32\" placeholder=\"Select below or type manually\" required>"
                "<label for=\"password\">Wi-Fi Password</label>"
                "<input id=\"password\" name=\"password\" type=\"password\" maxlength=\"64\">"
                "<button type=\"submit\">Start Connect</button>"
                "<div class=\"hint\">Nearby Wi-Fi networks</div>"
                "<div class=\"networks\">");

    for (uint16_t i = 0; i < record_count; ++i) {
        if (records[i].ssid[0] == '\0') {
            continue;
        }

        char escaped_ssid[96] = {0};
        html_escape((const char *)records[i].ssid, escaped_ssid, sizeof(escaped_ssid));
        append_html(html, WEB_PROV_HTML_MAX_LEN, &offset,
                    "<button class=\"network\" type=\"button\" data-ssid=\"%s\" "
                    "onclick=\"document.getElementById('ssid').value=this.dataset.ssid\">"
                    "<span class=\"ssid\">%s</span><span class=\"meta\">"
                    "<span class=\"wifi l%d\"><span class=\"a3\"></span><span class=\"a2\"></span><span class=\"a1\"></span><span class=\"dot\"></span></span>"
                    "%s</span></button>",
                    escaped_ssid,
                    escaped_ssid,
                    wifi_signal_level(records[i].rssi),
                    records[i].authmode == WIFI_AUTH_OPEN ? "" : "<span class=\"lock\">&#128274;</span>");
    }

    append_html(html, WEB_PROV_HTML_MAX_LEN, &offset,
                "</div>"
                "</form></section></main></body></html>");

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    esp_err_t ret = httpd_resp_send(req, html, HTTPD_RESP_USE_STRLEN);
    free(html);
    return ret;
}

/* 静默处理浏览器图标探测请求，避免产生无意义的 404 日志。 */
static esp_err_t empty_icon_get_handler(httpd_req_t *req)
{
    httpd_resp_set_status(req, "204 No Content");
    return httpd_resp_send(req, NULL, 0);
}

/* 显示提交的凭据是否连接成功；失败时自动跳回设置页。 */
static esp_err_t send_connection_result_page(httpd_req_t *req, bool success, const char *ssid)
{
    char escaped_ssid[96] = {0};
    char html[768] = {0};

    html_escape(ssid, escaped_ssid, sizeof(escaped_ssid));

    if (success) {
        snprintf(html, sizeof(html),
                 "<!doctype html><html><head><meta charset=\"utf-8\">"
                 "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
                 "<title>Connected</title>"
                 "<style>body{font-family:system-ui,-apple-system,Segoe UI,sans-serif;margin:40px;color:#172033;}"
                 "main{max-width:420px;margin:auto}.ok{color:#127a2a}</style></head><body><main>"
                 "<h1 class=\"ok\">Wi-Fi connected</h1>"
                 "<p>The device connected to <strong>%s</strong>.</p>"
                 "<p>You can close this page.</p>"
                 "</main></body></html>",
                 escaped_ssid);
    } else {
        snprintf(html, sizeof(html),
                 "<!doctype html><html><head><meta charset=\"utf-8\">"
                 "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
                 "<meta http-equiv=\"refresh\" content=\"3;url=/\">"
                 "<title>Connection failed</title>"
                 "<style>body{font-family:system-ui,-apple-system,Segoe UI,sans-serif;margin:40px;color:#172033;}"
                 "main{max-width:420px;margin:auto}.err{color:#b42318}</style></head><body><main>"
                 "<h1 class=\"err\">Wi-Fi connection failed</h1>"
                 "<p>The device could not connect to <strong>%s</strong>.</p>"
                 "<p>Returning to setup in 3 seconds...</p>"
                 "</main></body></html>",
                 escaped_ssid);
    }

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, html, HTTPD_RESP_USE_STRLEN);
}

/* 处理设置表单提交的 Wi-Fi 凭据。 */
static esp_err_t provision_post_handler(httpd_req_t *req)
{
    char body[WEB_PROV_FORM_MAX_LEN] = {0};
    char ssid[33] = {0};
    char password[65] = {0};

    ESP_RETURN_ON_ERROR(read_form_body(req, body, sizeof(body)), TAG, "Failed to receive provisioning form");

    form_get_value(body, "ssid", ssid, sizeof(ssid));
    form_get_value(body, "password", password, sizeof(password));

    if (ssid[0] == '\0') {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Missing SSID");
        return ESP_FAIL;
    }

    web_prov_connect_result_t result = WEB_PROV_CONNECT_FAILED;
    if (s_connect_handler != NULL) {
        result = s_connect_handler(ssid, password, s_connect_ctx);
    }

    return send_connection_result_page(req, result == WEB_PROV_CONNECT_SUCCESS, ssid);
}

/* 启动 HTTP 配网服务器，并注册所有网页端点。 */
esp_err_t web_prov_start(web_prov_connect_handler_t connect_handler, void *ctx)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    httpd_uri_t root_uri = {
        .uri = "/",
        .method = HTTP_GET,
        .handler = root_get_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t done_uri = {
        .uri = "/done.html",
        .method = HTTP_GET,
        .handler = root_get_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t favicon_uri = {
        .uri = "/favicon.ico",
        .method = HTTP_GET,
        .handler = empty_icon_get_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t apple_touch_icon_uri = {
        .uri = "/apple-touch-icon.png",
        .method = HTTP_GET,
        .handler = empty_icon_get_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t apple_touch_icon_precomposed_uri = {
        .uri = "/apple-touch-icon-precomposed.png",
        .method = HTTP_GET,
        .handler = empty_icon_get_handler,
        .user_ctx = NULL,
    };
    httpd_uri_t provision_uri = {
        .uri = "/provision",
        .method = HTTP_POST,
        .handler = provision_post_handler,
        .user_ctx = NULL,
    };

    s_connect_handler = connect_handler;
    s_connect_ctx = ctx;

    ESP_RETURN_ON_ERROR(httpd_start(&s_http_server, &config), TAG, "Failed to start HTTP server");
    ESP_RETURN_ON_ERROR(httpd_register_uri_handler(s_http_server, &root_uri), TAG, "Failed to register root page");
    ESP_RETURN_ON_ERROR(httpd_register_uri_handler(s_http_server, &done_uri), TAG, "Failed to register done page");
    ESP_RETURN_ON_ERROR(httpd_register_uri_handler(s_http_server, &favicon_uri), TAG, "Failed to register favicon handler");
    ESP_RETURN_ON_ERROR(httpd_register_uri_handler(s_http_server, &apple_touch_icon_uri), TAG, "Failed to register Apple icon handler");
    ESP_RETURN_ON_ERROR(httpd_register_uri_handler(s_http_server, &apple_touch_icon_precomposed_uri), TAG, "Failed to register Apple icon handler");
    ESP_RETURN_ON_ERROR(httpd_register_uri_handler(s_http_server, &provision_uri), TAG, "Failed to register provisioning form");

    return ESP_OK;
}

/* 停止 HTTP 配网服务器，并清理连接回调。 */
void web_prov_stop(void)
{
    if (s_http_server != NULL) {
        httpd_stop(s_http_server);
        s_http_server = NULL;
    }

    s_connect_handler = NULL;
    s_connect_ctx = NULL;
}
