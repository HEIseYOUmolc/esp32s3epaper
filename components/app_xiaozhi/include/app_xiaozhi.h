#pragma once

#include "esp_err.h"
#include "esp_xiaozhi_chat.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 应用层聊天事件回调类型
 * 当协议事件发生时调用，参数与 esp_xiaozhi_chat 的 event_callback 一致
 */
typedef void (*app_xiaozhi_event_cb_t)(esp_xiaozhi_chat_event_t event, void *event_data, void *ctx);

/**
 * 启动小智聊天（含 I2S 音频初始化）
 * 内部会调用 app_audio_init() 初始化 I2S 扬声器和麦克风
 */
esp_err_t app_xiaozhi_start(app_xiaozhi_event_cb_t event_cb, void *event_ctx);

/**
 * 停止小智聊天，清理所有资源
 */
esp_err_t app_xiaozhi_stop(void);

#ifdef __cplusplus
}
#endif
