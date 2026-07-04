#pragma once

#include "esp_err.h"
#include "freertos/FreeRTOS.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 初始化音频子系统
 * 从板级管理器获取 I2S 通道句柄（扬声器 + 麦克风）
 */
esp_err_t app_audio_init(void);

/**
 * 启动 3 个音频任务（AudioInputTask / OpusCodecTask / AudioOutputTask）
 * 在 app_audio_init() 之后、使用任何测试或聊天功能之前调用一次
 */
esp_err_t app_audio_start_tasks(void);

/**
 * 向扬声器写入 PCM 音频数据
 * @param pcm     PCM 数据缓冲区（16bit 立体声交错）
 * @param frames  帧数
 * @param timeout 超时 tick
 */
esp_err_t app_audio_out_write(const int16_t *pcm, size_t frames, TickType_t timeout);

/**
 * 从麦克风读取 PCM 音频数据
 * @param pcm     PCM 数据缓冲区（16bit 单声道）
 * @param frames  帧数
 * @param timeout 超时 tick
 */
esp_err_t app_audio_in_read(int16_t *pcm, size_t frames, TickType_t timeout);

/**
 * 播放正弦波（验证扬声器 I2S 硬件通路）
 * @param freq_hz     频率（Hz），如 1000
 * @param duration_ms 持续时长（毫秒）
 * @param volume_pct  音量百分比（0-100）
 */
esp_err_t app_audio_play_sine(int freq_hz, int duration_ms, int volume_pct);

/**
 * 初始化 OPUS 解码器（16kHz 单声道）
 * 在 audio_callback 接收 TTS 数据前调用一次
 */
esp_err_t app_audio_decoder_init(void);

/**
 * 解码并播放一帧 OPUS 音频数据
 * 内部完成: OPUS 解码 → 16kHz→24kHz 重采样 → mono→stereo → I2S 写入
 * @param opus_data OPUS 编码的音频帧
 * @param opus_len  数据长度（字节）
 */
esp_err_t app_audio_play_opus(const uint8_t *opus_data, int opus_len);

/**
 * 初始化 OPUS 编码器（16kHz 单声道 60ms 帧，VoIP 模式）
 * 在录制麦克风数据前调用一次
 */
esp_err_t app_audio_encoder_init(void);

/**
 * 开始录音测试（MIC → PCM 直通 → 扬声器）
 * 按下 BOOT 开始，InputTask 读 MIC raw PCM 推入 playback_queue，
 * OutputTask 收到后重采样+写入 I2S，实现实时回环
 */
esp_err_t app_audio_start_testing(void);

/**
 * 停止录音测试
 */
void app_audio_stop_testing(void);

/**
 * 查询是否正在录音测试中
 */
bool app_audio_is_testing(void);

#ifdef __cplusplus
}
#endif
