#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "esp_err.h"
#include "esp_event.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_xiaozhi_chat.h"
#include "esp_xiaozhi_info.h"
#include "app_network.h"
#include "app_mcp.h"
#include "app_audio.h"
#ifdef CONFIG_APP_REM_ENABLE
#include "rem_page.h"
#endif

/* 应用层日志标签 */
static const char *TAG = "application";

/* 小智聊天会话句柄，全局保持，所有回调共享 */
static esp_xiaozhi_chat_handle_t s_chat_hd;

/* BOOT 按键 GPIO */
#define BOOT_BUTTON_GPIO   GPIO_NUM_0

/* 按键任务句柄，音频就绪后通知 */
static TaskHandle_t s_button_task_hd = NULL;

/**
 * 音频数据回调
 * 服务器下发 TTS 语音时由 esp_xiaozhi_chat 调用
 * data: OPUS 编码的音频数据指针（仅在回调执行期间有效，不能异步持有）
 * len:  数据长度（字节）
 * ctx:  用户自定义上下文
 */
static void audio_callback(const uint8_t *data, int len, void *ctx)
{
    esp_err_t ret = app_audio_play_opus(data, len);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "音频播放失败: %s", esp_err_to_name(ret));
    }
}

/**
 * 聊天协议事件回调
 * 由 esp_xiaozhi_chat 在协议层事件发生时调用
 * event:      事件类型枚举（TTS 状态、文本、表情、错误等）
 * event_data: 事件附带数据，类型由 event 决定
 *               TTS_STATE → esp_xiaozhi_chat_tts_state_t*
 *               TEXT      → esp_xiaozhi_chat_text_data_t*
 *               EMOJI     → const char*
 *               ERROR     → esp_xiaozhi_chat_error_info_t*
 * ctx:        用户自定义上下文
 */
static void event_callback(esp_xiaozhi_chat_event_t event, void *event_data, void *ctx)
{
    switch (event) {
    case ESP_XIAOZHI_CHAT_EVENT_CHAT_TTS_STATE: {
        /* TTS 播报状态变化：开始 / 停止 / 句子开始 */
        esp_xiaozhi_chat_tts_state_t *tts = (esp_xiaozhi_chat_tts_state_t *)event_data;
        if (tts->state == ESP_XIAOZHI_CHAT_TTS_STATE_START) {
            ESP_LOGI(TAG, "TTS 开始播报");
#ifdef CONFIG_APP_REM_ENABLE
            /* 切到 ACTIVE 状态，播放 REM 动画 */
            rem_page_set_state(REM_STATE_ACTIVE);
#endif
        } else if (tts->state == ESP_XIAOZHI_CHAT_TTS_STATE_STOP) {
            ESP_LOGI(TAG, "TTS 播报结束");
#ifdef CONFIG_APP_REM_ENABLE
            /* 回到 IDLE 状态，显示静态图 */
            rem_page_set_state(REM_STATE_IDLE);
#endif
        }
        break;
    }
    case ESP_XIAOZHI_CHAT_EVENT_CHAT_TEXT: {
        /* 收到文本消息：用户 ASR 结果 或 AI 的 TTS 文本 */
        esp_xiaozhi_chat_text_data_t *txt = (esp_xiaozhi_chat_text_data_t *)event_data;
        ESP_LOGI(TAG, "文本 [%s]: %s",
                 txt->role == ESP_XIAOZHI_CHAT_TEXT_ROLE_USER ? "用户" : "助手",
                 txt->text);
        break;
    }
    case ESP_XIAOZHI_CHAT_EVENT_CHAT_EMOJI:
        /* AI 表情（如 "happy"、"thinking" 等） */
        ESP_LOGI(TAG, "表情: %s", (const char *)event_data);
        break;
    case ESP_XIAOZHI_CHAT_EVENT_CHAT_SPEECH_STARTED:
        ESP_LOGI(TAG, "语音开始（兼容旧事件）");
        break;
    case ESP_XIAOZHI_CHAT_EVENT_CHAT_SPEECH_STOPPED:
        ESP_LOGI(TAG, "语音结束（兼容旧事件）");
        break;
    case ESP_XIAOZHI_CHAT_EVENT_CHAT_ERROR: {
        /* 传输或协议层错误 */
        esp_xiaozhi_chat_error_info_t *err = (esp_xiaozhi_chat_error_info_t *)event_data;
        ESP_LOGE(TAG, "聊天错误: %s (错误码=%d)", err->source, err->code);
        break;
    }
    case ESP_XIAOZHI_CHAT_EVENT_CHAT_SYSTEM_CMD:
        /* 系统命令（如 "reboot"），是否执行由应用决定 */
        ESP_LOGW(TAG, "系统命令: %s", (const char *)event_data);
        break;
    default:
        break;
    }
}

/**
 * ESP 事件系统回调
 * 通过 esp_event_handler_register 注册到 ESP_XIAOZHI_CHAT_EVENTS 事件组
 * 处理连接状态和音频通道状态等系统级事件
 */
static void chat_esp_event_handler(void *arg, esp_event_base_t event_base,
                                   int32_t event_id, void *event_data)
{
    switch (event_id) {
    case ESP_XIAOZHI_CHAT_EVENT_CONNECTED: {
        ESP_LOGI(TAG, "已连接小智服务器，打开音频通道...");
        esp_err_t local_ret = esp_xiaozhi_chat_open_audio_channel(s_chat_hd, NULL, NULL, 0);
        if (local_ret != ESP_OK) {
            ESP_LOGW(TAG, "打开音频通道失败: %s", esp_err_to_name(local_ret));
        }
        break;
    }
    case ESP_XIAOZHI_CHAT_EVENT_DISCONNECTED:
        ESP_LOGI(TAG, "已断开小智服务器连接");
#ifdef CONFIG_APP_REM_ENABLE
        /* 断开时回到 IDLE 状态 */
        rem_page_set_state(REM_STATE_IDLE);
#endif
        break;
    case ESP_XIAOZHI_CHAT_EVENT_AUDIO_CHANNEL_OPENED:
        ESP_LOGI(TAG, "音频通道已打开，BOOT 按键可触发对话");
        if (s_button_task_hd) {
            xTaskNotifyGive(s_button_task_hd);
        }
        break;
    case ESP_XIAOZHI_CHAT_EVENT_AUDIO_CHANNEL_CLOSED:
        ESP_LOGI(TAG, "音频通道已关闭");
        break;
    default:
        break;
    }
}

/**
 * BOOT 按键轮询任务
 *
 * 检测 BOOT 按键（GPIO0，低电平有效）按下事件。
 * 未录音时按下 → 开始录音测试（MIC→OPUS编码→存储）
 * 录音中按下 → 停止录音并播放回放
 * 任务堆栈大小：2048 字节
 */
static void button_task(void *arg)
{
    gpio_config_t io_conf = {
        .pin_bit_mask = BIT64(BOOT_BUTTON_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io_conf);
    ESP_LOGI(TAG, "BOOT 按键初始化完成 (GPIO%d)，按下切换录音测试", BOOT_BUTTON_GPIO);

    /* 等待音频通道就绪 */
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

    int last_level = 1;

    while (1) {
        int level = gpio_get_level(BOOT_BUTTON_GPIO);

        if (last_level == 1 && level == 0) {
            vTaskDelay(pdMS_TO_TICKS(20));
            if (gpio_get_level(BOOT_BUTTON_GPIO) == 0) {
                if (app_audio_is_testing()) {
                    ESP_LOGI(TAG, "BOOT 按键按下，停止录音并播放...");
                    app_audio_stop_testing();
                } else {
                    ESP_LOGI(TAG, "BOOT 按键按下，开始录音测试...");
                    esp_err_t ret = app_audio_start_testing();
                    if (ret != ESP_OK) {
                        ESP_LOGW(TAG, "开始录音测试失败: %s", esp_err_to_name(ret));
                    }
                }
                while (gpio_get_level(BOOT_BUTTON_GPIO) == 0) {
                    vTaskDelay(pdMS_TO_TICKS(50));
                }
            }
        }

        last_level = level;
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

/**
 * 小智聊天任务
 *
 * 因为 esp_xiaozhi_chat_get_info() 内部发起 HTTPS 请求（TLS 握手、
 * 证书验证、JSON 解析），调用栈非常深。放到独立任务中运行，
 * 避免占用 main 任务的有限堆栈。
 *
 * 任务堆栈大小：8192 字节
 */
static void application_task(void *arg)
{
    /* 第一步：初始化音频子系统并验证扬声器 */
    app_audio_init();
    app_audio_start_tasks();
    app_audio_decoder_init();
    app_audio_encoder_init();
    ESP_LOGI(TAG, "播放 1kHz 正弦波 1 秒验证扬声器...");
    esp_err_t audio_ret = app_audio_play_sine(1000, 1000, 50);
    if (audio_ret == ESP_OK) {
        ESP_LOGI(TAG, "正弦波播放完成，扬声器正常");
    } else {
        ESP_LOGW(TAG, "正弦波播放失败: %s", esp_err_to_name(audio_ret));
    }

    /* 第二步：从服务器获取设备信息 */
    esp_xiaozhi_chat_info_t info = {0};
    esp_err_t ret = esp_xiaozhi_chat_get_info(&info);
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "序列号: %s, 支持WS=%d 支持MQTT=%d",
                 info.serial_number, info.has_websocket_config, info.has_mqtt_config);
        esp_xiaozhi_chat_free_info(&info);
    } else {
        ESP_LOGW(TAG, "获取设备信息失败: %s，继续执行", esp_err_to_name(ret));
    }

    /* 第二步：初始化 MCP 引擎，注册设备控制工具 */
    app_mcp_init();

    /* 第三步：创建聊天配置，关联回调和 MCP 引擎 */
    esp_xiaozhi_chat_config_t config = ESP_XIAOZHI_CHAT_DEFAULT_CONFIG();
    config.audio_callback = audio_callback;
    config.event_callback = event_callback;
    config.audio_callback_ctx = NULL;
    config.event_callback_ctx = NULL;
    config.mcp_engine = app_mcp_get_engine();
    config.owns_mcp_engine = true;

    /* 第四步：初始化聊天会话 */
    ret = esp_xiaozhi_chat_init(&config, &s_chat_hd);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "聊天初始化失败: %s", esp_err_to_name(ret));
        goto cleanup;
    }

    /* 第五步：注册 ESP 事件系统处理器 */
    ret = esp_event_handler_register(ESP_XIAOZHI_CHAT_EVENTS, ESP_EVENT_ANY_ID,
                                     chat_esp_event_handler, NULL);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "事件处理器注册失败: %s", esp_err_to_name(ret));
        esp_xiaozhi_chat_deinit(s_chat_hd);
        goto cleanup;
    }

    /* 第六步：启动聊天会话，连接小智服务器 */
    ret = esp_xiaozhi_chat_start(s_chat_hd);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "聊天启动失败: %s", esp_err_to_name(ret));
        esp_event_handler_unregister(ESP_XIAOZHI_CHAT_EVENTS, ESP_EVENT_ANY_ID,
                                     chat_esp_event_handler);
        esp_xiaozhi_chat_deinit(s_chat_hd);
        goto cleanup;
    }

    ESP_LOGI(TAG, "小智聊天会话已启动（任务: application_task）");

cleanup:
    vTaskDelete(NULL);
}

/**
 * 启动小智聊天会话（在独立任务中运行）
 *
 * 创建 application_task 任务，在其中执行：
 *   get_info → MCP init → chat init → event register → chat start
 *
 * 必须在网络就绪（app_network_start_and_wait 返回 OK）之后调用
 *
 * @return ESP_OK（始终返回成功，错误在任务内处理）
 */
esp_err_t application_start(void)
{
    BaseType_t ret = xTaskCreate(application_task, "app_chat", 8192, NULL, 5, NULL);
    if (ret != pdPASS) {
        ESP_LOGE(TAG, "创建聊天任务失败");
        return ESP_ERR_NO_MEM;
    }

    ret = xTaskCreate(button_task, "btn_chat", 2048, NULL, 3, &s_button_task_hd);
    if (ret != pdPASS) {
        ESP_LOGW(TAG, "创建按键任务失败");
    }

    return ESP_OK;
}
