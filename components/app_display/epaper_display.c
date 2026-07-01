#include "epaper_display.h"

#include <stdbool.h>
#include <stddef.h>

#include "esp_board_manager.h"
#include "esp_board_manager_err.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "epaper_port.h"
#include "GUI_Paint.h"
#include "ImageData.h"

static const char *TAG = "epaper_display";

static bool s_board_ready;

/* 初始化 Board Manager。若已经初始化，则复用现有状态。 */
static esp_err_t board_manager_prepare(void)
{
    if (s_board_ready) {
        return ESP_OK;
    }

    esp_err_t ret = esp_board_manager_init();
    if (ret != ESP_OK && ret != ESP_BOARD_ERR_MANAGER_ALREADY_INIT) {
        ESP_LOGE(TAG, "Board Manager init failed: %s", esp_err_to_name(ret));
        return ret;
    }

    s_board_ready = true;
    return ESP_OK;
}

/* 优先从 PSRAM 申请单色显存，失败时回退到内部 RAM。 */
static UBYTE *alloc_mono_framebuffer(void)
{
    UBYTE *image = (UBYTE *)heap_caps_malloc(EPD_SIZE_MONO, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (image == NULL) {
        image = (UBYTE *)heap_caps_malloc(EPD_SIZE_MONO, MALLOC_CAP_8BIT);
    }
    return image;
}

/* 使用官方 GUI_Paint 在 1bpp 显存上绘制三行测试文字。 */
static void draw_text_frame(UBYTE *image, const char *line1, const char *line2, const char *line3)
{
    const char *text1 = (line1 != NULL && line1[0] != '\0') ? line1 : "HELLO";
    const char *text2 = (line2 != NULL && line2[0] != '\0') ? line2 : "ESP32-S3";
    const char *text3 = (line3 != NULL && line3[0] != '\0') ? line3 : "EPAPER READY";

    Paint_NewImage(image, EPD_WIDTH, EPD_HEIGHT, 0, WHITE);
    Paint_SetScale(2);
    Paint_SelectImage(image);
    Paint_Clear(WHITE);

    Paint_DrawRectangle(8, 8, EPD_WIDTH - 9, EPD_HEIGHT - 9, BLACK, DOT_PIXEL_2X2, DRAW_FILL_EMPTY);
    Paint_DrawString_EN(48, 80, text1, &Font48, BLACK, WHITE);
    Paint_DrawString_EN(48, 190, text2, &Font48, BLACK, WHITE);
    Paint_DrawString_EN(48, 300, text3, &Font36, BLACK, WHITE);
    Paint_DrawLine(48, 390, EPD_WIDTH - 48, 390, BLACK, DOT_PIXEL_2X2, LINE_STYLE_SOLID);
    Paint_DrawString_EN(48, 410, "BMGR + official EPD", &Font24, BLACK, WHITE);
}

/* 将已经准备好的 1bpp 图像缓冲区刷到 e-Paper，并保持显示一段时间。 */
static esp_err_t show_framebuffer(const UBYTE *image, const char *name, uint32_t hold_ms)
{
    ESP_LOGI(TAG, "Showing ImageData frame: %s", name);
    EPD_Init();
    EPD_Display_Base(image);
    vTaskDelay(pdMS_TO_TICKS(hold_ms));
    EPD_Sleep();
    return ESP_OK;
}

#if defined(CONFIG_IMG_SOURCE_EMBEDDED)
typedef struct {
    const char *name;
    const unsigned char *data;
    UWORD width;
    UWORD height;
} epaper_icon_t;

/* 把 ImageData.c 中的多个小图标排成网格，绘制到统一显存中。 */
static void draw_icon_grid(UBYTE *image, const epaper_icon_t *icons, size_t icon_count)
{
    const UWORD cell_w = 120;
    const UWORD cell_h = 120;
    const UWORD start_x = 28;
    const UWORD start_y = 28;
    const UWORD columns = 6;

    Paint_NewImage(image, EPD_WIDTH, EPD_HEIGHT, 0, WHITE);
    Paint_SetScale(2);
    Paint_SelectImage(image);
    Paint_Clear(WHITE);
    Paint_DrawRectangle(8, 8, EPD_WIDTH - 9, EPD_HEIGHT - 9, BLACK, DOT_PIXEL_2X2, DRAW_FILL_EMPTY);

    for (size_t i = 0; i < icon_count; i++) {
        UWORD col = i % columns;
        UWORD row = i / columns;
        UWORD x = start_x + col * cell_w + (cell_w - icons[i].width) / 2;
        UWORD y = start_y + row * cell_h + (cell_h - icons[i].height) / 2;

        if ((x + icons[i].width) <= EPD_WIDTH && (y + icons[i].height) <= EPD_HEIGHT) {
            Paint_ReadBmp(icons[i].data, x, y, icons[i].width, icons[i].height);
        }
    }
}

/* 生成一页图标测试画面，并复用通用刷屏函数显示出来。 */
static esp_err_t show_icon_page(UBYTE *image,
                                const char *name,
                                const epaper_icon_t *icons,
                                size_t icon_count,
                                uint32_t hold_ms)
{
    ESP_LOGI(TAG, "Rendering ImageData icon page: %s", name);
    draw_icon_grid(image, icons, icon_count);
    return show_framebuffer(image, name, hold_ms);
}
#endif

/* 对外接口：初始化板级资源和 e-Paper port，然后显示三行基础文字。 */
esp_err_t epaper_display_show_text(const char *line1, const char *line2, const char *line3)
{
    ESP_RETURN_ON_ERROR(board_manager_prepare(), TAG, "Failed to prepare Board Manager");
    ESP_RETURN_ON_ERROR(epaper_port_attach_bmgr(), TAG, "Failed to attach e-Paper port");

    UBYTE *image = alloc_mono_framebuffer();
    ESP_RETURN_ON_FALSE(image != NULL, ESP_ERR_NO_MEM, TAG, "Failed to allocate e-Paper framebuffer");

    draw_text_frame(image, line1, line2, line3);

    ESP_LOGI(TAG, "Initializing e-Paper panel");
    EPD_Init();
    ESP_LOGI(TAG, "Writing e-Paper framebuffer");
    EPD_Display(image);
    ESP_LOGI(TAG, "Putting e-Paper panel to sleep");
    EPD_Sleep();

    heap_caps_free(image);
    return ESP_OK;
}

/* 对外接口：循环显示 ImageData.c 中的整屏图像。 */
esp_err_t epaper_display_cycle_images(uint32_t rounds, uint32_t hold_ms)
{
    ESP_RETURN_ON_ERROR(board_manager_prepare(), TAG, "Failed to prepare Board Manager");
    ESP_RETURN_ON_ERROR(epaper_port_attach_bmgr(), TAG, "Failed to attach e-Paper port");

    if (hold_ms == 0) {
        hold_ms = 3000;
    }

    UBYTE *image = alloc_mono_framebuffer();
    ESP_RETURN_ON_FALSE(image != NULL, ESP_ERR_NO_MEM, TAG, "Failed to allocate e-Paper framebuffer");

    for (uint32_t round = 0; rounds == 0 || round < rounds; round++) {
        ESP_LOGI(TAG, "ImageData cycle round %lu", (unsigned long)(round + 1));
        ESP_RETURN_ON_ERROR(show_framebuffer(gImage_image, "gImage_image 800x480", hold_ms),
                            TAG,
                            "Failed to show gImage_image");
    }

    heap_caps_free(image);
    return ESP_OK;
}

/* 对外接口：确保 e-Paper port 已绑定后，让屏幕进入低功耗休眠状态。 */
esp_err_t epaper_display_sleep(void)
{
    ESP_RETURN_ON_ERROR(board_manager_prepare(), TAG, "Failed to prepare Board Manager");
    ESP_RETURN_ON_ERROR(epaper_port_attach_bmgr(), TAG, "Failed to attach e-Paper port");
    EPD_Sleep();
    return ESP_OK;
}
