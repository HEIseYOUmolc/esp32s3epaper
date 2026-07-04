cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(esp32_xiaozhi_chat)

set(LV_CONF_PATH "${CMAKE_SOURCE_DIR}/components/app_display/lvgl/lv_conf.h")
idf_build_set_property(COMPILE_OPTIONS "-DLV_CONF_PATH=\"${LV_CONF_PATH}\"" APPEND)
