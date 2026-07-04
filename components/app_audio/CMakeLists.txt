idf_component_register(
    SRCS "app_audio.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES
        esp_board_manager
        driver
        78__esp-opus
)
