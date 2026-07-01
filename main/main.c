#include <stdio.h>
#include "esp_err.h"

#include "app_network.h"
#include "epaper_test.h"
#include "esp_board_manager.h"
void app_main(void)
{
    ESP_ERROR_CHECK(esp_board_manager_init());
    ESP_ERROR_CHECK(app_network_start_and_wait());
    ESP_ERROR_CHECK(epaper_test_cycle_images(1, 3000));
    //epaper_test_show_text("Hello, ESP32s3!", "OpenAI Chat", "");
}
