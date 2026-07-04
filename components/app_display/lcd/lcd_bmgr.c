#include "lcd_bmgr.h"

#include <string.h>
#include "esp_log.h"
#include "esp_check.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_st7789.h"
#include "esp_board_manager.h"
#include "esp_board_manager_err.h"
#include "esp_board_periph.h"
#include "periph_gpio.h"
#include "periph_spi.h"
#include "periph_ledc.h"

static const char *TAG = "lcd_bmgr";

#define LCD_WIDTH      240
#define LCD_HEIGHT     240
#define LCD_SPI_NAME   "spi_lcd"

static esp_lcd_panel_io_handle_t s_io = NULL;
static esp_lcd_panel_handle_t s_panel = NULL;
static periph_ledc_handle_t *s_ledc = NULL;
static bool s_attached = false;

static esp_err_t get_gpio_pin(const char *name, gpio_num_t *pin)
{
    periph_gpio_handle_t *gpio_handle = NULL;
    ESP_RETURN_ON_ERROR(esp_board_manager_get_periph_handle(name, (void **)&gpio_handle),
                        TAG, "Failed to get %s", name);
    ESP_RETURN_ON_FALSE(gpio_handle != NULL, ESP_ERR_INVALID_STATE,
                        TAG, "%s handle is NULL", name);
    *pin = gpio_handle->gpio_num;
    return ESP_OK;
}

esp_err_t lcd_bmgr_attach(esp_lcd_panel_io_handle_t *io,
                           esp_lcd_panel_handle_t *panel)
{
    if (s_attached) {
        *io = s_io;
        *panel = s_panel;
        return ESP_OK;
    }

    periph_spi_handle_t *spi = NULL;
    int r = esp_board_periph_ref_handle(LCD_SPI_NAME, (void **)&spi);
    ESP_RETURN_ON_FALSE(r == 0, ESP_FAIL, TAG, "SPI handle '%s' failed", LCD_SPI_NAME);

    gpio_num_t pin_cs, pin_dc, pin_rst;
    ESP_RETURN_ON_ERROR(get_gpio_pin("gpio_lcd_cs", &pin_cs), TAG, "GPIO CS failed");
    ESP_RETURN_ON_ERROR(get_gpio_pin("gpio_lcd_dc", &pin_dc), TAG, "GPIO DC failed");
    ESP_RETURN_ON_ERROR(get_gpio_pin("gpio_lcd_res", &pin_rst), TAG, "GPIO RST failed");

    esp_lcd_panel_io_spi_config_t io_cfg = {
        .cs_gpio_num = pin_cs,
        .dc_gpio_num = pin_dc,
        .spi_mode = 0,
        .pclk_hz = 40 * 1000 * 1000,
        .trans_queue_depth = 10,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
    };
    ESP_RETURN_ON_ERROR(
        esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)spi->spi_port, &io_cfg, &s_io),
        TAG, "Panel IO create failed");

    esp_lcd_panel_dev_config_t panel_cfg = {
        .reset_gpio_num = pin_rst,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
    };
    ESP_RETURN_ON_ERROR(
        esp_lcd_new_panel_st7789(s_io, &panel_cfg, &s_panel),
        TAG, "ST7789 panel create failed");

    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(s_panel), TAG, "Panel reset failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(s_panel), TAG, "Panel init failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_invert_color(s_panel, true), TAG, "Color invert failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(s_panel, true), TAG, "Display on failed");

    /* Get LEDC backlight handle (already initialized by BMGR) */
    ESP_RETURN_ON_ERROR(
        esp_board_manager_get_periph_handle("ledc_backlight", (void **)&s_ledc),
        TAG, "Failed to get ledc_backlight");

    *io = s_io;
    *panel = s_panel;
    s_attached = true;

    ESP_LOGI(TAG, "ST7789 LCD attached via BMGR: 240x240 @ 40MHz SPI");
    return ESP_OK;
}

esp_err_t lcd_bmgr_backlight_on(void)
{
    ESP_RETURN_ON_FALSE(s_ledc, ESP_ERR_INVALID_STATE, TAG, "Backlight not attached");
    ledc_set_duty(s_ledc->speed_mode, s_ledc->channel, 8191);
    ledc_update_duty(s_ledc->speed_mode, s_ledc->channel);
    return ESP_OK;
}

esp_err_t lcd_bmgr_backlight_off(void)
{
    ESP_RETURN_ON_FALSE(s_ledc, ESP_ERR_INVALID_STATE, TAG, "Backlight not attached");
    ledc_set_duty(s_ledc->speed_mode, s_ledc->channel, 0);
    ledc_update_duty(s_ledc->speed_mode, s_ledc->channel);
    return ESP_OK;
}

esp_err_t lcd_bmgr_detach(void)
{
    if (!s_attached) return ESP_OK;

    if (s_panel) {
        esp_lcd_panel_disp_on_off(s_panel, false);
        esp_lcd_panel_del(s_panel);
        s_panel = NULL;
    }
    if (s_io) {
        esp_lcd_panel_io_del(s_io);
        s_io = NULL;
    }
    esp_board_periph_unref_handle(LCD_SPI_NAME);
    lcd_bmgr_backlight_off();
    s_ledc = NULL;
    s_attached = false;
    return ESP_OK;
}
