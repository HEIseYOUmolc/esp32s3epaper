#pragma once

#include "esp_err.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_dev.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t lcd_bmgr_attach(esp_lcd_panel_io_handle_t *io,
                           esp_lcd_panel_handle_t *panel);

esp_err_t lcd_bmgr_backlight_on(void);
esp_err_t lcd_bmgr_backlight_off(void);
esp_err_t lcd_bmgr_detach(void);

#ifdef __cplusplus
}
#endif
