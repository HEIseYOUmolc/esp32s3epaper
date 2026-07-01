set(srcs
    "epaper_display.c"
    "epaper_test.c"
)

idf_component_register(
    SRCS ${srcs}
    INCLUDE_DIRS "include"
    PRIV_REQUIRES 
        esp_board_manager
        epaper_port
        epaper_lib
        heap
)