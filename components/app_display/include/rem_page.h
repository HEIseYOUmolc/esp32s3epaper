#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * REM 面部动画状态
 * IDLE:   待机状态，显示静态帧（等待唤醒/对话结束）
 * ACTIVE: 活跃状态，循环播放 4 帧动画（TTS 播报中）
 */
typedef enum {
    REM_STATE_IDLE,
    REM_STATE_ACTIVE,
} rem_state_t;

/**
 * 显示 REM 页面
 * 初始化 LCD → 启动 LVGL → 创建 UI（静态图 + 动画帧）
 */
esp_err_t rem_page_show(void);

/**
 * 销毁 REM 页面
 * 停止 LVGL → 关闭背光
 */
esp_err_t rem_page_destroy(void);

/**
 * 切换 REM 面部动画状态
 * @param state IDLE: 显示静态图；ACTIVE: 播放动画
 */
esp_err_t rem_page_set_state(rem_state_t state);

#ifdef __cplusplus
}
#endif
