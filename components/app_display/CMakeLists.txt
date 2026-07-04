set(srcs "")

if(CONFIG_APP_DISPLAY_ENABLE_EPAPER)
  list(APPEND srcs
    "epaper/epaper_display.c"
    "epaper/epaper_test.c"
    "epaper/port/epaper_port.c"
    "epaper/port/epaper_bsp.c"
    "epaper/port/ImageData.c"
    "epaper/lib/GUI_Paint.c"
    "epaper/lib/GUI_BMPfile.c"
    "epaper/lib/Fonts/font.c"
    "epaper/lib/Fonts/fonts.c"
  )
  file(GLOB_RECURSE embed_fon_files "epaper/lib/Fonts/*.FON")
else()
  set(embed_fon_files "")
endif()

if(CONFIG_APP_DISPLAY_ENABLE_LCD)
  list(APPEND srcs
    "lcd/lcd_bmgr.c"
    "lcd/lcd_port.c"
    "lvgl/lvgl_test_page.c"
  )
endif()

if(CONFIG_APP_REM_ENABLE)
  list(APPEND srcs
    "lvgl/rem/rem_page.c"
    "lvgl/rem/frame1.c"
    "lvgl/rem/frame2.c"
    "lvgl/rem/frame3.c"
    "lvgl/rem/frame4.c"
  )
endif()

set(priv_requires
  esp_board_manager
  heap
)

if(CONFIG_APP_DISPLAY_ENABLE_EPAPER)
  list(APPEND priv_requires esp_driver_gpio esp_driver_spi)
endif()

if(CONFIG_APP_DISPLAY_ENABLE_LCD)
  list(APPEND priv_requires esp_lcd driver lvgl esp_lvgl_port)
endif()

idf_component_register(
  SRCS ${srcs}
  INCLUDE_DIRS
    "include"
    "lvgl"
    "epaper/port"
    "epaper/lib"
    "epaper/lib/Fonts"
  EMBED_FILES ${embed_fon_files}
  PRIV_REQUIRES ${priv_requires}
)
