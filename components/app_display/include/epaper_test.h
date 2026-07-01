#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 显示三行基础测试文字，用于验证 e-Paper 显示链路。
 * 这个函数面向 main.c 调用，内部会走 display 层完成具体刷屏。
 */
esp_err_t epaper_test_show_text(const char *line1, const char *line2, const char *line3);

/* 循环显示 ImageData.c 中的官方测试图像。
 * rounds 为循环次数，传入 0 表示无限循环。
 * hold_ms 为每张图的停留时间，传入 0 时使用默认时间。
 */
esp_err_t epaper_test_cycle_images(uint32_t rounds, uint32_t hold_ms);

#ifdef __cplusplus
}
#endif
