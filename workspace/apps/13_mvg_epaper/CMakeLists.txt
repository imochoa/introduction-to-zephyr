cmake_minimum_required(VERSION 3.20.0)

set(EPAPER_DEMO_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../10_demo_epaper)
list(APPEND DTS_ROOT ${CMAKE_CURRENT_SOURCE_DIR} ${EPAPER_DEMO_DIR})

# Keep credentials in an untracked file so pristine builds can still load them.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/secrets.conf")
  list(APPEND EXTRA_CONF_FILE "${CMAKE_CURRENT_SOURCE_DIR}/secrets.conf")
endif()

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(mvg_epaper)

target_sources(app PRIVATE
  src/main.c
  src/mvg_data.c
  src/mvg_ui.c
  ${EPAPER_DEMO_DIR}/drivers/display/uc8253.c
)
