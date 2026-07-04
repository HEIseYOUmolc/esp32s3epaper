#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include "esp_log.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_board_manager.h"
#include "driver/i2s_std.h"
#include "opus.h"
#include "app_audio.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"

static const char *TAG = "app_audio";

/* I2S 通道句柄 */
static i2s_chan_handle_t s_tx_handle = NULL;
static i2s_chan_handle_t s_rx_handle = NULL;

/* OPUS 编解码器句柄 */
static OpusDecoder *s_opus_decoder = NULL;
static OpusEncoder *s_opus_encoder = NULL;

/* ===== I2S 时钟独占控制 =====
 * TX(24000Hz 立体声) 与 RX(16000Hz 单声道) 共享 I2S_NUM_0,
 * 同一时间只能使能一个方向以保证采样率正确 */
static SemaphoreHandle_t s_i2s_mutex = NULL;
static bool s_tx_enabled = false;
static bool s_rx_enabled = false;

static void app_audio_enable_tx_only(void)
{
    if (!s_i2s_mutex) return;
    xSemaphoreTake(s_i2s_mutex, portMAX_DELAY);
    if (!s_tx_enabled) {
        if (s_rx_handle) { i2s_channel_disable(s_rx_handle); s_rx_enabled = false; }
        if (s_tx_handle) { i2s_channel_enable(s_tx_handle); s_tx_enabled = true; }
    }
    xSemaphoreGive(s_i2s_mutex);
}

static void app_audio_enable_rx_only(void)
{
    if (!s_i2s_mutex) return;
    xSemaphoreTake(s_i2s_mutex, portMAX_DELAY);
    if (!s_rx_enabled) {
        if (s_tx_handle) { i2s_channel_disable(s_tx_handle); s_tx_enabled = false; }
        if (s_rx_handle) { i2s_channel_enable(s_rx_handle); s_rx_enabled = true; }
    }
    xSemaphoreGive(s_i2s_mutex);
}

/* ===== 音频消息结构 ===== */
typedef struct {
    int16_t *pcm;        /* PCM data (heap-allocated, ownership transfers) */
    int pcm_samples;
    uint8_t *opus;       /* OPUS data (heap-allocated, ownership transfers) */
    int opus_len;
} audio_msg_t;

/* FreeRTOS 队列 */
static QueueHandle_t s_playback_queue  = NULL;  /* Input/Codec → Output: PCM 待播放 */
static QueueHandle_t s_encode_queue    = NULL;  /* Input → Codec: PCM 待编码（聊天用） */
static QueueHandle_t s_decode_queue    = NULL;  /* 外部 → Codec: OPUS 待解码（聊天用） */

/* 事件组：通知 AudioInputTask 切换模式 */
static EventGroupHandle_t s_audio_events = NULL;
#define AUDIO_EVENT_TESTING_RUNNING  (1 << 0)

/* 信号量：通知 OpusCodecTask 有数据到来 */
static SemaphoreHandle_t s_codec_sem = NULL;

#define MAX_PLAYBACK_QUEUE  4
#define MAX_ENCODE_QUEUE    2
#define MAX_DECODE_QUEUE    40
#define OPUS_FRAME_SAMPLES  960

/* ===== 任务句柄 ===== */
static TaskHandle_t s_input_task_handle   = NULL;
static TaskHandle_t s_codec_task_handle   = NULL;
static TaskHandle_t s_output_task_handle  = NULL;

static void resample_16k_to_24k_stereo(const int16_t *in, int in_samples,
                                       int16_t *out, int *out_frames);

/* ===== 3 个任务实现 ===== */

/* AudioInputTask (priority 8, stack ~4096)
 * 等待事件组 → 读 MIC PCM → push raw PCM 到 playback_queue */
static void audio_input_task(void *arg)
{
    ESP_LOGI(TAG, "AudioInputTask 启动");
    int16_t *frame = heap_caps_malloc(OPUS_FRAME_SAMPLES * sizeof(int16_t), MALLOC_CAP_8BIT);
    if (!frame) {
        ESP_LOGE(TAG, "AudioInputTask 内存分配失败");
        vTaskDelete(NULL);
        return;
    }

    while (1) {
        EventBits_t bits = xEventGroupWaitBits(s_audio_events,
            AUDIO_EVENT_TESTING_RUNNING,
            pdFALSE, pdFALSE, portMAX_DELAY);

        if (bits & AUDIO_EVENT_TESTING_RUNNING) {
            app_audio_enable_rx_only();

            esp_err_t ret = app_audio_in_read(frame, OPUS_FRAME_SAMPLES, pdMS_TO_TICKS(200));
            if (ret != ESP_OK) continue;

            int16_t *pcm = heap_caps_malloc(OPUS_FRAME_SAMPLES * sizeof(int16_t), MALLOC_CAP_8BIT);
            if (!pcm) continue;
            memcpy(pcm, frame, OPUS_FRAME_SAMPLES * sizeof(int16_t));

            audio_msg_t msg = { .pcm = pcm, .pcm_samples = OPUS_FRAME_SAMPLES };
            if (xQueueSend(s_playback_queue, &msg, pdMS_TO_TICKS(100)) != pdPASS) {
                free(pcm);
            }
            continue;
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

/* OpusCodecTask (priority 2, stack ~24576)
 * 聊天用编解码：decode_queue → opus_decode → playback_queue
 * 测试期间空闲（input 直接走 playback_queue） */
static void opus_codec_task(void *arg)
{
    ESP_LOGI(TAG, "OpusCodecTask 启动");
    (void)s_encode_queue; /* 聊天时使用 */

    while (1) {
        xSemaphoreTake(s_codec_sem, portMAX_DELAY);

        audio_msg_t msg;

        /* 处理 decode 请求 */
        while (xQueueReceive(s_decode_queue, &msg, 0) == pdTRUE) {
            if (msg.opus && s_opus_decoder) {
                int16_t *pcm = heap_caps_malloc(OPUS_FRAME_SAMPLES * sizeof(int16_t), MALLOC_CAP_8BIT);
                if (!pcm) { free(msg.opus); continue; }

                int samples = opus_decode(s_opus_decoder, msg.opus, msg.opus_len,
                                          pcm, OPUS_FRAME_SAMPLES, 0);
                free(msg.opus);

                if (samples > 0) {
                    audio_msg_t out = { .pcm = pcm, .pcm_samples = samples };
                    if (xQueueSend(s_playback_queue, &out, pdMS_TO_TICKS(100)) != pdPASS) {
                        free(pcm);
                    }
                } else {
                    free(pcm);
                }
            }
        }
    }
}

/* AudioOutputTask (priority 4, stack ~4096)
 * playback_queue → resample 16→24k → mono→stereo → I2S write */
static void audio_output_task(void *arg)
{
    ESP_LOGI(TAG, "AudioOutputTask 启动");

    while (1) {
        audio_msg_t msg;
        if (xQueueReceive(s_playback_queue, &msg, portMAX_DELAY) == pdTRUE) {
            if (!msg.pcm) continue;

            app_audio_enable_tx_only();

            int out_frames = msg.pcm_samples * 24000 / 16000;
            int16_t *stereo = heap_caps_malloc(out_frames * 2 * sizeof(int16_t), MALLOC_CAP_8BIT);
            if (!stereo) { free(msg.pcm); continue; }

            resample_16k_to_24k_stereo(msg.pcm, msg.pcm_samples, stereo, &out_frames);
            free(msg.pcm);

            app_audio_out_write(stereo, out_frames, pdMS_TO_TICKS(200));
            free(stereo);
        }
    }
}

/* ===== 公共 API ===== */

esp_err_t app_audio_init(void)
{
    void *handle = NULL;

    ESP_RETURN_ON_ERROR(
        esp_board_manager_get_periph_handle("i2s_audio_out", &handle),
        TAG, "获取扬声器 I2S 句柄失败");
    s_tx_handle = (i2s_chan_handle_t)handle;
    ESP_LOGI(TAG, "扬声器 I2S 句柄: %p", s_tx_handle);

    handle = NULL;
    esp_err_t ret = esp_board_manager_get_periph_handle("i2s_audio_in", &handle);
    if (ret == ESP_OK) {
        s_rx_handle = (i2s_chan_handle_t)handle;
        ESP_LOGI(TAG, "麦克风 I2S 句柄: %p", s_rx_handle);
    } else {
        ESP_LOGW(TAG, "未找到麦克风 I2S，录音功能禁用");
    }

    s_tx_enabled = false;
    s_rx_enabled = false;

    return ESP_OK;
}

esp_err_t app_audio_start_tasks(void)
{
    if (s_input_task_handle) return ESP_OK;

    if (!s_tx_handle) {
        ESP_LOGE(TAG, "I2S 未初始化");
        return ESP_ERR_INVALID_STATE;
    }

    s_i2s_mutex = xSemaphoreCreateMutex();
    if (!s_i2s_mutex) {
        ESP_LOGE(TAG, "创建 I2S 互斥锁失败");
        return ESP_ERR_NO_MEM;
    }

    s_playback_queue = xQueueCreate(MAX_PLAYBACK_QUEUE, sizeof(audio_msg_t));
    s_encode_queue   = xQueueCreate(MAX_ENCODE_QUEUE, sizeof(audio_msg_t));
    s_decode_queue   = xQueueCreate(MAX_DECODE_QUEUE, sizeof(audio_msg_t));
    if (!s_playback_queue || !s_encode_queue || !s_decode_queue) {
        ESP_LOGE(TAG, "创建消息队列失败");
        return ESP_ERR_NO_MEM;
    }

    s_audio_events = xEventGroupCreate();
    s_codec_sem = xSemaphoreCreateBinary();
    if (!s_audio_events || !s_codec_sem) {
        ESP_LOGE(TAG, "创建事件组/信号量失败");
        return ESP_ERR_NO_MEM;
    }

    BaseType_t ret;

    ret = xTaskCreate(audio_input_task, "aud_input", 4096, NULL, 8, &s_input_task_handle);
    if (ret != pdPASS) { ESP_LOGE(TAG, "创建 AudioInputTask 失败"); return ESP_ERR_NO_MEM; }

    ret = xTaskCreate(opus_codec_task, "opus_codec", 24576, NULL, 2, &s_codec_task_handle);
    if (ret != pdPASS) { ESP_LOGE(TAG, "创建 OpusCodecTask 失败"); return ESP_ERR_NO_MEM; }

    ret = xTaskCreate(audio_output_task, "aud_output", 4096, NULL, 4, &s_output_task_handle);
    if (ret != pdPASS) { ESP_LOGE(TAG, "创建 AudioOutputTask 失败"); return ESP_ERR_NO_MEM; }

    ESP_LOGI(TAG, "3 个音频任务已启动 (input:prio8, codec:prio2, output:prio4)");
    return ESP_OK;
}

esp_err_t app_audio_out_write(const int16_t *pcm, size_t frames, TickType_t timeout)
{
    if (!s_tx_handle || !pcm) return ESP_ERR_INVALID_ARG;

    size_t bytes_written = 0;
    size_t bytes = frames * 2 * sizeof(int16_t);
    esp_err_t ret = i2s_channel_write(s_tx_handle, pcm, bytes, &bytes_written, timeout);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "I2S 写入失败: %s", esp_err_to_name(ret));
        return ret;
    }
    if (bytes_written < bytes) {
        ESP_LOGW(TAG, "I2S 写入不足: %d/%d 字节", bytes_written, bytes);
    }
    return ESP_OK;
}

esp_err_t app_audio_in_read(int16_t *pcm, size_t frames, TickType_t timeout)
{
    if (!s_rx_handle || !pcm) return ESP_ERR_INVALID_ARG;

    size_t bytes_read = 0;
    size_t bytes = frames * sizeof(int16_t);
    esp_err_t ret = i2s_channel_read(s_rx_handle, pcm, bytes, &bytes_read, timeout);
    if (ret != ESP_OK) return ret;
    if (bytes_read < bytes) {
        memset((uint8_t *)pcm + bytes_read, 0, bytes - bytes_read);
    }
    return ESP_OK;
}

esp_err_t app_audio_play_sine(int freq_hz, int duration_ms, int volume_pct)
{
    if (!s_tx_handle) return ESP_ERR_INVALID_STATE;

    app_audio_enable_tx_only();

    const int sample_rate = 24000;
    const int total_frames = sample_rate * duration_ms / 1000;
    const float amp = (volume_pct / 100.0f) * 30000.0f;

    size_t buf_bytes = total_frames * 2 * sizeof(int16_t);
    int16_t *buf = (int16_t *)heap_caps_malloc(buf_bytes, MALLOC_CAP_SPIRAM);
    if (!buf) {
        ESP_LOGE(TAG, "无法分配正弦波缓冲区 (%d 字节)", buf_bytes);
        return ESP_ERR_NO_MEM;
    }

    for (int i = 0; i < total_frames; i++) {
        int16_t s = (int16_t)(amp * sinf(2.0f * 3.14159265f * freq_hz * i / sample_rate));
        buf[i * 2] = s;
        buf[i * 2 + 1] = s;
    }

    esp_err_t ret = app_audio_out_write(buf, total_frames, pdMS_TO_TICKS(duration_ms + 1000));
    heap_caps_free(buf);
    return ret;
}

esp_err_t app_audio_decoder_init(void)
{
    if (s_opus_decoder) return ESP_OK;

    int err;
    s_opus_decoder = opus_decoder_create(16000, 1, &err);
    if (err != OPUS_OK) {
        ESP_LOGE(TAG, "OPUS 解码器创建失败: %d (%s)", err, opus_strerror(err));
        s_opus_decoder = NULL;
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "OPUS 解码器已创建（16kHz 单声道）");
    return ESP_OK;
}

static void resample_16k_to_24k_stereo(const int16_t *in, int in_samples,
                                       int16_t *out, int *out_frames)
{
    int dst = in_samples * 24000 / 16000;
    for (int i = 0; i < dst; i++) {
        float src_pos = (float)i * 16000.0f / 24000.0f;
        int src_idx = (int)src_pos;
        float frac = src_pos - src_idx;
        int s0 = in[src_idx];
        int s1 = (src_idx + 1 < in_samples) ? in[src_idx + 1] : s0;
        int16_t sample = (int16_t)(s0 + (int)((s1 - s0) * frac));
        out[i * 2] = sample;
        out[i * 2 + 1] = sample;
    }
    *out_frames = dst;
}

/* 同步播放 OPUS（用于 chat callback，栈安全：heap 缓冲） */
esp_err_t app_audio_play_opus(const uint8_t *opus_data, int opus_len)
{
    if (!s_opus_decoder) {
        ESP_LOGW(TAG, "OPUS 解码器未初始化");
        return ESP_ERR_INVALID_STATE;
    }

    int16_t *pcm_mono = heap_caps_malloc(960 * sizeof(int16_t), MALLOC_CAP_8BIT);
    if (!pcm_mono) {
        ESP_LOGE(TAG, "解码缓冲区分配失败");
        return ESP_ERR_NO_MEM;
    }

    int frame_samples = opus_decode(s_opus_decoder, opus_data, opus_len,
                                    pcm_mono, 960, 0);
    if (frame_samples < 0) {
        ESP_LOGW(TAG, "OPUS 解码失败: %d (%s)", frame_samples, opus_strerror(frame_samples));
        free(pcm_mono);
        return ESP_FAIL;
    }

    app_audio_enable_tx_only();

    int out_frames = frame_samples * 24000 / 16000;
    int16_t *pcm_stereo = heap_caps_malloc(out_frames * 2 * sizeof(int16_t), MALLOC_CAP_8BIT);
    if (!pcm_stereo) {
        ESP_LOGE(TAG, "重采样缓冲区分配失败");
        free(pcm_mono);
        return ESP_ERR_NO_MEM;
    }

    resample_16k_to_24k_stereo(pcm_mono, frame_samples, pcm_stereo, &out_frames);
    esp_err_t ret = app_audio_out_write(pcm_stereo, out_frames, pdMS_TO_TICKS(200));
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "I2S 播放失败: %s", esp_err_to_name(ret));
    }

    free(pcm_stereo);
    free(pcm_mono);
    return ret;
}

esp_err_t app_audio_encoder_init(void)
{
    if (s_opus_encoder) return ESP_OK;

    int err;
    s_opus_encoder = opus_encoder_create(16000, 1, OPUS_APPLICATION_VOIP, &err);
    if (err != OPUS_OK) {
        ESP_LOGE(TAG, "OPUS 编码器创建失败: %d", err);
        return ESP_FAIL;
    }
    opus_encoder_ctl(s_opus_encoder, OPUS_SET_BITRATE(24000));
    opus_encoder_ctl(s_opus_encoder, OPUS_SET_COMPLEXITY(5));
    ESP_LOGI(TAG, "OPUS 编码器已创建（16kHz 单声道 60ms帧）");
    return ESP_OK;
}

/* ===== 录音测试模式（简化版，直通 PCM 回环） =====
 * start_testing → set event bit → InputTask 读 MIC → push raw PCM → playback_queue
 * → OutputTask resample → I2S 播放
 * 无需 OPUS 编解码，像 record_and_play 一样直读直写 */

esp_err_t app_audio_start_testing(void)
{
    if (!s_audio_events) {
        ESP_LOGW(TAG, "音频任务未启动");
        return ESP_ERR_INVALID_STATE;
    }
    if (!s_rx_handle) {
        ESP_LOGW(TAG, "麦克风不可用");
        return ESP_ERR_INVALID_STATE;
    }
    if (xEventGroupGetBits(s_audio_events) & AUDIO_EVENT_TESTING_RUNNING) {
        return ESP_OK;
    }

    audio_msg_t tmp;
    while (xQueueReceive(s_playback_queue, &tmp, 0) == pdTRUE) {
        if (tmp.pcm) free(tmp.pcm);
    }

    xEventGroupSetBits(s_audio_events, AUDIO_EVENT_TESTING_RUNNING);
    ESP_LOGI(TAG, "录音测试开始（PCM 直通回环）...");
    return ESP_OK;
}

void app_audio_stop_testing(void)
{
    if (!s_audio_events) return;
    if (!(xEventGroupGetBits(s_audio_events) & AUDIO_EVENT_TESTING_RUNNING)) return;

    xEventGroupClearBits(s_audio_events, AUDIO_EVENT_TESTING_RUNNING);
    ESP_LOGI(TAG, "录音测试停止");
}

bool app_audio_is_testing(void)
{
    if (!s_audio_events) return false;
    return xEventGroupGetBits(s_audio_events) & AUDIO_EVENT_TESTING_RUNNING;
}
