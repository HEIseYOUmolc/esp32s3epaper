#include "rem_page.h"
#include "lcd_port.h"
#include "lcd_bmgr.h"

#include "esp_log.h"
#include "esp_check.h"

#include "lvgl.h"
#include "esp_lvgl_port.h"

/* 外部 LVGL 图像数据（通过 frame1-4.c 编译嵌入） */
LV_IMG_DECLARE(frame1);
LV_IMG_DECLARE(frame2);
LV_IMG_DECLARE(frame3);
LV_IMG_DECLARE(frame4);

/* 日志标签 */
static const char *TAG = "rem_page";

/* 全局 UI 对象指针 */
static lv_disp_t *s_disp = NULL;     /* LVGL 显示器句柄 */
static lv_obj_t *s_idle_img = NULL;  /* 静态帧（IDLE 状态显示） */
static lv_obj_t *s_animimg = NULL;   /* 动画图像（ACTIVE 状态显示） */

/**
 * 创建 REM 页面 UI
 *
 * 布局：
 *   1. 全屏 scr，清除 padding 和边框
 *   2. 静态帧 s_idle_img：显示 frame1，默认可见
 *   3. 动画 s_animimg：4 帧循环（frame1→frame4），2000ms/UINT32_MAX 次，
 *      默认隐藏（由 rem_page_set_state 控制显隐切换）
 */
static void create_ui(void)
{
    /* 创建全屏屏幕对象 */
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_style_pad_all(scr, 0, 0);
    lv_obj_set_style_border_width(scr, 0, 0);
    lv_screen_load(scr);

    /* 创建静态帧（IDLE 状态） */
    s_idle_img = lv_img_create(scr);
    lv_img_set_src(s_idle_img, &frame1);
    lv_obj_set_pos(s_idle_img, 0, 0);

    /* 创建动画（ACTIVE 状态）：4 帧无限循环 */
    static const void *frames[] = {&frame1, &frame2, &frame3, &frame4};
    s_animimg = lv_animimg_create(scr);
    lv_animimg_set_src(s_animimg, frames, 4);
    lv_animimg_set_duration(s_animimg, 2000);        /* 完整循环 2 秒 */
    lv_animimg_set_repeat_count(s_animimg, UINT32_MAX); /* 无限循环 */
    lv_obj_set_pos(s_animimg, 0, 0);
    lv_animimg_start(s_animimg);

    /* 默认显示 IDLE（隐藏动画） */
    lv_obj_add_flag(s_animimg, LV_OBJ_FLAG_HIDDEN);
}

/**
 * 切换 REM 面部动画状态
 *
 * IDLE  → 显示静态帧，隐藏动画
 * ACTIVE → 隐藏静态帧，显示并播放动画
 *
 * 通过 LV_OBJ_FLAG_HIDDEN 控制显隐，不影响对象生命周期。
 *
 * @param state 目标状态
 * @return ESP_OK 成功；ESP_ERR_INVALID_STATE UI 未初始化
 */
esp_err_t rem_page_set_state(rem_state_t state)
{
    if (!s_disp) {
        return ESP_ERR_INVALID_STATE;
    }
    lvgl_port_lock(0);
    if (state == REM_STATE_IDLE) {
        lv_obj_clear_flag(s_idle_img, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_animimg, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_idle_img, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_animimg, LV_OBJ_FLAG_HIDDEN);
    }
    lvgl_port_unlock();
    return ESP_OK;
}

/**
 * 显示 REM 页面
 *
 * 启动顺序：
 *   1. 通过板级管理器挂载 LCD 面板
 *   2. 打开背光
 *   3. 初始化 LVGL 运行环境
 *   4. 注册显示器（全屏 240×240，RGB565，PSRAM 双缓冲）
 *   5. 在 LVGL 线程中创建 UI
 */
esp_err_t rem_page_show(void)
{
    /* 挂载 LCD 面板 */
    esp_lcd_panel_io_handle_t io_handle = NULL;
    esp_lcd_panel_handle_t panel_handle = NULL;
    ESP_RETURN_ON_ERROR(lcd_bmgr_attach(&io_handle, &panel_handle), TAG, "LCD 面板挂载失败");
    lcd_bmgr_backlight_on();

    /* 初始化 LVGL 端口 */
    const lvgl_port_cfg_t lvgl_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    ESP_RETURN_ON_ERROR(lvgl_port_init(&lvgl_cfg), TAG, "LVGL 端口初始化失败");

    /* 添加显示器（全屏 240×240） */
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
    ESP_RETURN_ON_FALSE(s_disp, ESP_FAIL, TAG, "LVGL 添加显示器失败");

    /* 在 LVGL 任务中创建 UI */
    lvgl_port_lock(0);
    create_ui();
    lvgl_port_unlock();

    ESP_LOGI(TAG, "REM 页面已启动");
    return ESP_OK;
}

/**
 * 销毁 REM 页面
 *
 * 清理顺序：
 *   1. 移除 LVGL 显示器
 *   2. 反初始化 LVGL 端口
 *   3. 关闭 LCD 背光
 */
esp_err_t rem_page_destroy(void)
{
    lvgl_port_lock(0);

    if (s_disp) {
        lvgl_port_remove_disp(s_disp);
        s_disp = NULL;
    }

    lvgl_port_unlock();
    lvgl_port_deinit();

    lcd_bmgr_backlight_off();

    return ESP_OK;
}
