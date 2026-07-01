#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 初始化 Board Manager 与 e-Paper port，并显示三行基础英文内容。
 * line1、line2、line3 允许传入 NULL 或空字符串，此时会使用默认测试文字。
 */
esp_err_t epaper_display_show_text(const char *line1, const char *line2, const char *line3);

/* 循环显示 ImageData.c 中的官方测试图像。
 * rounds 为循环次数，传入 0 表示无限循环。
 * hold_ms 为每张图的停留时间，传入 0 时默认停留 3000 ms。
 */
esp_err_t epaper_display_cycle_images(uint32_t rounds, uint32_t hold_ms);

/* 使用官方驱动接口让 e-Paper 进入休眠，降低屏幕和驱动电路功耗。 */
esp_err_t epaper_display_sleep(void);

#ifdef __cplusplus
}
#endif
