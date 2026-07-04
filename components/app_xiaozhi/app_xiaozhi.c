#include <stdint.h>
#include <string.h>
#include "esp_log.h"
#include "esp_check.h"
#include "esp_event.h"
#include "esp_xiaozhi_chat.h"
#include "esp_xiaozhi_info.h"
#include "app_audio.h"
#include "app_xiaozhi.h"

/* 日志标签 */
static const char *TAG = "app_xiaozhi";

/* 聊天会话句柄 */
static esp_xiaozhi_chat_handle_t s_chat_hd = 0;

/* 用户注册的应用层事件回调 */
static app_xiaozhi_event_cb_t s_event_cb = NULL;
static void *s_event_ctx = NULL;

/**
 * 音频数据回调
 * 服务器下发 TTS 音频时由 esp_xiaozhi_chat 内部调用
 * TODO: OPUS 解码 → 重采样 → app_audio_out_write()
 */
static void audio_callback(const uint8_t *data, int len, void *ctx)
{
    ESP_LOGD(TAG, "收到音频数据: %d 字节", len);
}

/**
 * 协议事件回调
 * 将协议层事件转发到用户注册的应用层回调
 */
static void event_callback(esp_xiaozhi_chat_event_t event, void *event_data, void *ctx)
{
    if (s_event_cb) {
        s_event_cb(event, event_data, s_event_ctx);
    }
}

/**
 * ESP 系统事件回调
 * 处理连接/断开/音频通道等系统级事件
 */
static void chat_esp_event_handler(void *arg, esp_event_base_t event_base,
                                   int32_t event_id, void *event_data)
{
    switch (event_id) {
    case ESP_XIAOZHI_CHAT_EVENT_CONNECTED:
        ESP_LOGI(TAG, "已连接小智服务器");
        return;
    case ESP_XIAOZHI_CHAT_EVENT_DISCONNECTED:
        ESP_LOGI(TAG, "已断开小智服务器连接");
        return;
    case ESP_XIAOZHI_CHAT_EVENT_AUDIO_CHANNEL_OPENED:
        ESP_LOGI(TAG, "音频通道已打开");
        return;
    case ESP_XIAOZHI_CHAT_EVENT_AUDIO_CHANNEL_CLOSED:
        ESP_LOGI(TAG, "音频通道已关闭");
        return;
    default:
        return;
    }
}

/**
 * 启动小智聊天（集成 I2S 音频）
 *
 * 封装了完整的聊天生命周期：
 *   - 初始化 I2S 音频（app_audio_init）
 *   - 获取服务器设备信息
 *   - 创建并启动聊天会话
 *   - 注册事件处理器
 *
 * @param event_cb  应用层事件回调（接收协议事件）
 * @param event_ctx 回调上下文指针
 * @return ESP_OK 成功，否则对应错误码
 */
esp_err_t app_xiaozhi_start(app_xiaozhi_event_cb_t event_cb, void *event_ctx)
{
    s_event_cb = event_cb;
    s_event_ctx = event_ctx;

    /* 初始化 I2S 音频驱动 */
    ESP_RETURN_ON_ERROR(app_audio_init(), TAG, "音频初始化失败");

    /* 获取服务器设备信息 */
    esp_xiaozhi_chat_info_t info = {0};
    esp_err_t ret = esp_xiaozhi_chat_get_info(&info);
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "设备序列号: %s", info.serial_number);
        esp_xiaozhi_chat_free_info(&info);
    } else {
        ESP_LOGW(TAG, "获取设备信息失败: %s", esp_err_to_name(ret));
    }

    /* 创建聊天配置 */
    esp_xiaozhi_chat_config_t config = ESP_XIAOZHI_CHAT_DEFAULT_CONFIG();
    config.audio_callback = audio_callback;
    config.event_callback = event_callback;
    config.audio_callback_ctx = NULL;
    config.event_callback_ctx = NULL;

    /* 初始化聊天会话 */
    ret = esp_xiaozhi_chat_init(&config, &s_chat_hd);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "聊天初始化失败: %s", esp_err_to_name(ret));
        return ret;
    }

    /* 注册 ESP 系统事件处理器 */
    ret = esp_event_handler_register(ESP_XIAOZHI_CHAT_EVENTS, ESP_EVENT_ANY_ID,
                                     chat_esp_event_handler, NULL);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "事件处理器注册失败: %s", esp_err_to_name(ret));
        esp_xiaozhi_chat_deinit(s_chat_hd);
        return ret;
    }

    /* 启动聊天会话 */
    ret = esp_xiaozhi_chat_start(s_chat_hd);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "聊天启动失败: %s", esp_err_to_name(ret));
        esp_event_handler_unregister(ESP_XIAOZHI_CHAT_EVENTS, ESP_EVENT_ANY_ID,
                                     chat_esp_event_handler);
        esp_xiaozhi_chat_deinit(s_chat_hd);
        return ret;
    }

    ESP_LOGI(TAG, "小智聊天已启动（含音频）");
    return ESP_OK;
}

/**
 * 停止小智聊天
 * 按逆序清理：停止会话 → 注销事件处理器 → 销毁会话
 */
esp_err_t app_xiaozhi_stop(void)
{
    if (s_chat_hd == 0) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_xiaozhi_chat_stop(s_chat_hd);
    esp_event_handler_unregister(ESP_XIAOZHI_CHAT_EVENTS, ESP_EVENT_ANY_ID,
                                 chat_esp_event_handler);
    esp_xiaozhi_chat_deinit(s_chat_hd);
    s_chat_hd = 0;
    return ESP_OK;
}
