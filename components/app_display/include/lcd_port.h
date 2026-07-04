#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LCD_WIDTH   240
#define LCD_HEIGHT  240

esp_err_t lcd_test_run(void);

#ifdef __cplusplus
}
#endif
