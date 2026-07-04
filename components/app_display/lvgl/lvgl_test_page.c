#include "lvgl_test_page.h"
#include "lcd_port.h"
#include "lcd_bmgr.h"

#include "esp_log.h"
#include "esp_check.h"

#include "lvgl.h"
#include "esp_lvgl_port.h"

static const char *TAG = "lvgl_test";

#define COLOR_BG     0x1a1a2e
#define COLOR_HEADER 0x16213e
#define COLOR_ACCENT 0x00d2ff
#define COLOR_GREEN  0x4ecca3
#define COLOR_PINK   0xe23e57
#define COLOR_TEXT   0xcccccc

static lv_disp_t *s_disp = NULL;

static void arc_anim_cb(void *var, int32_t v)
{
    lv_arc_set_value((lv_obj_t *)var, v);
}

static void color_anim_cb(void *var, int32_t v)
{
    lv_obj_set_style_bg_color((lv_obj_t *)var, lv_color_hsv_to_rgb(v, 80, 90), 0);
}

static void create_demo_ui(void)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(scr, 0, 0);
    lv_obj_set_style_bg_color(scr, lv_color_hex(COLOR_BG), 0);
    lv_screen_load(scr);

    lv_obj_t *header = lv_obj_create(scr);
    lv_obj_set_size(header, LV_PCT(100), 48);
    lv_obj_set_style_bg_color(header, lv_color_hex(COLOR_HEADER), 0);
    lv_obj_set_style_border_width(header, 0, 0);
    lv_obj_set_style_radius(header, 0, 0);
    lv_obj_set_style_pad_all(header, 0, 0);

    lv_obj_t *title = lv_label_create(header);
    lv_label_set_text(title, "Xiaozhi ESP32-S3");
    lv_obj_set_style_text_color(title, lv_color_hex(COLOR_ACCENT), 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_16, 0);
    lv_obj_center(title);

    lv_obj_t *body = lv_obj_create(scr);
    lv_obj_set_width(body, LV_PCT(100));
    lv_obj_set_flex_grow(body, 1);
    lv_obj_set_style_border_width(body, 0, 0);
    lv_obj_set_style_radius(body, 0, 0);
    lv_obj_set_style_bg_color(body, lv_color_hex(COLOR_BG), 0);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(body, 8, 0);

    lv_obj_t *l1 = lv_label_create(body);
    lv_label_set_text(l1, "ST7789 240x240 @ 40MHz SPI");
    lv_obj_set_style_text_color(l1, lv_color_hex(COLOR_TEXT), 0);

    lv_obj_t *l2 = lv_label_create(body);
    lv_label_set_text(l2, "BMGR + LVGL 9 Ready");
    lv_obj_set_style_text_color(l2, lv_color_hex(COLOR_GREEN), 0);

    lv_obj_t *l3 = lv_label_create(body);
    lv_label_set_text(l3, "PSRAM: Octal 80MHz");
    lv_obj_set_style_text_color(l3, lv_color_hex(COLOR_PINK), 0);

    lv_obj_t *arc_row = lv_obj_create(body);
    lv_obj_set_width(arc_row, LV_PCT(100));
    lv_obj_set_flex_grow(arc_row, 1);
    lv_obj_set_style_border_width(arc_row, 0, 0);
    lv_obj_set_style_radius(arc_row, 0, 0);
    lv_obj_set_style_bg_color(arc_row, lv_color_hex(COLOR_BG), 0);
    lv_obj_set_flex_flow(arc_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_all(arc_row, 0, 0);

    lv_obj_t *arc = lv_arc_create(arc_row);
    lv_obj_set_size(arc, 110, 110);
    lv_arc_set_range(arc, 0, 100);
    lv_arc_set_bg_angles(arc, 0, 360);
    lv_arc_set_rotation(arc, 90);
    lv_obj_set_style_arc_color(arc, lv_color_hex(COLOR_ACCENT), LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(arc, 8, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, lv_color_hex(0x333355), LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, 6, LV_PART_MAIN);

    lv_obj_t *arc_label = lv_label_create(arc_row);
    lv_label_set_text(arc_label, "LVGL\nAnimation");
    lv_obj_set_style_text_color(arc_label, lv_color_hex(COLOR_TEXT), 0);
    lv_obj_align(arc_label, LV_ALIGN_CENTER, 0, 0);

    lv_anim_t a1;
    lv_anim_init(&a1);
    lv_anim_set_var(&a1, arc);
    lv_anim_set_exec_cb(&a1, arc_anim_cb);
    lv_anim_set_values(&a1, 0, 100);
    lv_anim_set_duration(&a1, 3000);
    lv_anim_set_repeat_count(&a1, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_playback_time(&a1, 3000);
    lv_anim_start(&a1);

    lv_obj_t *bottom = lv_obj_create(scr);
    lv_obj_set_size(bottom, LV_PCT(100), 56);
    lv_obj_set_style_border_width(bottom, 0, 0);
    lv_obj_set_style_radius(bottom, 0, 0);
    lv_obj_set_style_bg_color(bottom, lv_color_hex(COLOR_HEADER), 0);
    lv_obj_center(bottom);

    lv_obj_t *btn = lv_button_create(bottom);
    lv_obj_center(btn);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0x0f3460), 0);
    lv_obj_set_style_shadow_width(btn, 8, 0);
    lv_obj_set_style_shadow_color(btn, lv_color_hex(COLOR_ACCENT), 0);
    lv_obj_set_style_radius(btn, 10, 0);

    lv_obj_t *btn_label = lv_label_create(btn);
    lv_label_set_text(btn_label, "Hello LVGL 9");
    lv_obj_set_style_text_color(btn_label, lv_color_hex(0xffffff), 0);

    lv_anim_t a2;
    lv_anim_init(&a2);
    lv_anim_set_var(&a2, btn);
    lv_anim_set_exec_cb(&a2, color_anim_cb);
    lv_anim_set_values(&a2, 0, 360);
    lv_anim_set_duration(&a2, 6000);
    lv_anim_set_repeat_count(&a2, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a2);
}

esp_err_t lvgl_test_page_show(void)
{
    esp_lcd_panel_io_handle_t io_handle = NULL;
    esp_lcd_panel_handle_t panel_handle = NULL;
    ESP_RETURN_ON_ERROR(lcd_bmgr_attach(&io_handle, &panel_handle), TAG, "BMGR attach failed");
    lcd_bmgr_backlight_on();

    const lvgl_port_cfg_t lvgl_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    ESP_RETURN_ON_ERROR(lvgl_port_init(&lvgl_cfg), TAG, "LVGL port init failed");

    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle = io_handle,
        .panel_handle = panel_handle,
        .buffer_size = LCD_WIDTH * LCD_HEIGHT,
        .double_buffer = true,
        .hres = LCD_WIDTH,
        .vres = LCD_HEIGHT,
        .monochrome = false,
        .color_format = LV_COLOR_FORMAT_RGB565,
        .flags = {
            .buff_dma = false,
            .buff_spiram = true,
            .swap_bytes = false,
        },
    };
    s_disp = lvgl_port_add_disp(&disp_cfg);
    ESP_RETURN_ON_FALSE(s_disp, ESP_FAIL, TAG, "LVGL add display failed");

    lvgl_port_lock(0);
    create_demo_ui();
    lvgl_port_unlock();

    ESP_LOGI(TAG, "LVGL test page running");
    return ESP_OK;
}
