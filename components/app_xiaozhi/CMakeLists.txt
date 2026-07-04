idf_component_register(
    SRCS "app_xiaozhi.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES
        esp_xiaozhi
        app_audio
        app_network
        esp_event
)
