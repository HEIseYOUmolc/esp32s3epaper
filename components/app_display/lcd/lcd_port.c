#include "lcd_port.h"
#include "lcd_bmgr.h"

#include <string.h>
#include "esp_log.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_ops.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "lcd_port";

static uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
}

static esp_err_t fill_screen(esp_lcd_panel_handle_t panel, uint16_t color)
{
    size_t fb_size = LCD_WIDTH * LCD_HEIGHT * sizeof(uint16_t);
    uint16_t *buf = heap_caps_malloc(fb_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) buf = heap_caps_malloc(fb_size, MALLOC_CAP_8BIT);
    ESP_RETURN_ON_FALSE(buf, ESP_ERR_NO_MEM, TAG, "Fill buf alloc failed");

    for (size_t i = 0; i < LCD_WIDTH * LCD_HEIGHT; i++) buf[i] = color;
    esp_err_t err = esp_lcd_panel_draw_bitmap(panel, 0, 0, LCD_WIDTH, LCD_HEIGHT, buf);
    heap_caps_free(buf);
    return err;
}

static esp_err_t test_color_bars(esp_lcd_panel_handle_t panel)
{
    size_t fb_size = LCD_WIDTH * LCD_HEIGHT * sizeof(uint16_t);
    uint16_t *fb = heap_caps_malloc(fb_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!fb) fb = heap_caps_malloc(fb_size, MALLOC_CAP_8BIT);
    ESP_RETURN_ON_FALSE(fb, ESP_ERR_NO_MEM, TAG, "FB alloc failed");

    uint16_t colors[] = {
        rgb565(255, 0, 0), rgb565(0, 255, 0), rgb565(0, 0, 255),
        rgb565(255, 255, 0), rgb565(0, 255, 255), rgb565(255, 0, 255),
        rgb565(255, 255, 255), rgb565(128, 128, 128),
    };
    int bar_w = LCD_WIDTH / (sizeof(colors) / sizeof(colors[0]));

    for (int i = 0; i < (int)(sizeof(colors) / sizeof(colors[0])); i++) {
        int x0 = i * bar_w;
        for (int y = 0; y < LCD_HEIGHT / 2; y++) {
            for (int x = x0; x < x0 + bar_w && x < LCD_WIDTH; x++) {
                fb[y * LCD_WIDTH + x] = colors[i];
            }
        }
    }

    for (int y = LCD_HEIGHT / 2; y < LCD_HEIGHT; y++) {
        int rel_y = y - LCD_HEIGHT / 2;
        for (int x = 0; x < LCD_WIDTH; x++) {
            int r = (rel_y * 255) / (LCD_HEIGHT / 2);
            int g = (x * 255) / LCD_WIDTH;
            int b = 255 - r;
            fb[y * LCD_WIDTH + x] = rgb565(r, g, b);
        }
    }

    esp_err_t err = esp_lcd_panel_draw_bitmap(panel, 0, 0, LCD_WIDTH, LCD_HEIGHT, fb);
    heap_caps_free(fb);
    return err;
}

static esp_err_t test_color_cycle(esp_lcd_panel_handle_t panel)
{
    uint16_t colors[] = {
        rgb565(255, 0, 0), rgb565(0, 255, 0), rgb565(0, 0, 255),
        rgb565(255, 255, 0), rgb565(0, 255, 255), rgb565(255, 0, 255),
        rgb565(255, 255, 255),
    };
    for (int i = 0; i < (int)(sizeof(colors) / sizeof(colors[0])); i++) {
        ESP_RETURN_ON_ERROR(fill_screen(panel, colors[i]), TAG, "Fill failed");
        vTaskDelay(pdMS_TO_TICKS(500));
    }
    return ESP_OK;
}

static esp_err_t test_shapes(esp_lcd_panel_handle_t panel)
{
    size_t fb_size = LCD_WIDTH * LCD_HEIGHT * sizeof(uint16_t);
    uint16_t *fb = heap_caps_malloc(fb_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!fb) fb = heap_caps_malloc(fb_size, MALLOC_CAP_8BIT);
    ESP_RETURN_ON_FALSE(fb, ESP_ERR_NO_MEM, TAG, "FB alloc failed");

    uint16_t bg = rgb565(30, 30, 30);
    for (size_t i = 0; i < LCD_WIDTH * LCD_HEIGHT; i++) fb[i] = bg;

    for (int y = 10; y < 70; y++)
        for (int x = 10; x < 70; x++)
            fb[y * LCD_WIDTH + x] = rgb565(255, 0, 0);

    for (int y = 10; y < 70; y++)
        for (int x = 90; x < 150; x++)
            fb[y * LCD_WIDTH + x] = rgb565(0, 255, 0);

    for (int y = 10; y < 70; y++)
        for (int x = 170; x < 230; x++)
            fb[y * LCD_WIDTH + x] = rgb565(0, 0, 255);

    for (int y = 90; y < 150; y++)
        for (int x = 10; x < 110; x++)
            fb[y * LCD_WIDTH + x] = rgb565(255, 255, 0);

    for (int y = 90; y < 150; y++)
        for (int x = 130; x < 230; x++)
            fb[y * LCD_WIDTH + x] = rgb565(0, 255, 255);

    for (int y = 170; y < 230; y++)
        for (int x = 50; x < 190; x++)
            fb[y * LCD_WIDTH + x] = rgb565(255, 0, 255);

    esp_err_t err = esp_lcd_panel_draw_bitmap(panel, 0, 0, LCD_WIDTH, LCD_HEIGHT, fb);
    heap_caps_free(fb);
    return err;
}

esp_err_t lcd_test_run(void)
{
    ESP_LOGI(TAG, "Starting LCD comprehensive test");

    esp_lcd_panel_io_handle_t io = NULL;
    esp_lcd_panel_handle_t panel = NULL;
    ESP_RETURN_ON_ERROR(lcd_bmgr_attach(&io, &panel), TAG, "BMGR attach failed");
    lcd_bmgr_backlight_on();

    ESP_LOGI(TAG, "Test 1: Color bars + gradient");
    ESP_RETURN_ON_ERROR(test_color_bars(panel), TAG, "Color bars failed");
    vTaskDelay(pdMS_TO_TICKS(2000));

    ESP_LOGI(TAG, "Test 2: Color fill cycle");
    ESP_RETURN_ON_ERROR(test_color_cycle(panel), TAG, "Color cycle failed");

    ESP_LOGI(TAG, "Test 3: Shapes");
    ESP_RETURN_ON_ERROR(test_shapes(panel), TAG, "Shapes test failed");
    vTaskDelay(pdMS_TO_TICKS(3000));

    lcd_bmgr_detach();
    ESP_LOGI(TAG, "LCD test completed");
    return ESP_OK;
}
