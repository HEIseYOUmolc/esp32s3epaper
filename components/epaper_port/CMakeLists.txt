idf_component_register(
  SRCS "epaper_bsp.c" "epaper_port.c" "ImageData.c"
  REQUIRES epaper_lib
  PRIV_REQUIRES esp_driver_gpio esp_driver_spi esp_board_manager heap
  INCLUDE_DIRS "./")
