#include <stdio.h>
#include "esp_err.h"

#include "esp_board_manager.h"
#include "app_network.h"
#ifdef CONFIG_APP_REM_ENABLE
#include "rem_page.h"
#else
#include "lvgl_test_page.h"
#endif

extern esp_err_t application_start(void);

void app_main(void)
{
    ESP_ERROR_CHECK(esp_board_manager_init());
    ESP_ERROR_CHECK(app_network_start_and_wait());
#ifdef CONFIG_APP_REM_ENABLE
    rem_page_show();
#else
    lvgl_test_page_show();
#endif
    ESP_ERROR_CHECK(application_start());
}
