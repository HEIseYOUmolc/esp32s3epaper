idf_component_register(
     SRCS "main.c" 
     INCLUDE_DIRS "."
     PRIV_REQUIRES 
          esp_board_manager
          app_network 
          app_display 
)
                       
