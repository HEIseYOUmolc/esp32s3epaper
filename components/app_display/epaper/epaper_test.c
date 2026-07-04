#include "epaper_test.h"

#include "esp_log.h"

#include "epaper_display.h"

static const char *TAG = "epaper_test";

/* 测试入口：显示三行文字，用于快速验证绘图、刷屏和休眠链路。 */
esp_err_t epaper_test_show_text(const char *line1, const char *line2, const char *line3)
{
    ESP_LOGI(TAG, "Starting e-Paper text display test");
    return epaper_display_show_text(line1, line2, line3);
}

/* 测试入口：循环显示官方 ImageData 图像，用于确认图片数据和刷屏时序。 */
esp_err_t epaper_test_cycle_images(uint32_t rounds, uint32_t hold_ms)
{
    ESP_LOGI(TAG, "Starting e-Paper ImageData cycle test");
    return epaper_display_cycle_images(rounds, hold_ms);
}
