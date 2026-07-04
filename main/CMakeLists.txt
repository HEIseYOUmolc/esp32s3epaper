idf_component_register(
     SRCS "main.c" "application.c"
     INCLUDE_DIRS "."
     PRIV_REQUIRES 
          esp_board_manager
          app_network 
          app_display
          esp_xiaozhi
          app_audio
          app_mcp
          driver 
)
                       
