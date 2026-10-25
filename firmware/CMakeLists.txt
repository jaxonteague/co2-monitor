cmake_minimum_required(VERSION 3.20.0)
list(APPEND BOARD_ROOT ${CMAKE_CURRENT_LIST_DIR})
# Preserve the space-free junction path: automatic board discovery resolves
# Windows junctions to the Desktop path, which the IDE Kconfig parser rejects.
if(CMAKE_HOST_WIN32)
    set(BOARD_DIRECTORIES "${CMAKE_CURRENT_LIST_DIR}/boards/others/co2_monitor")
endif()
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(co2_monitor)
target_sources(app PRIVATE
    src/main.c
    src/app.c
    src/sensors.c
    src/epaper.c
    src/epaper_font.c
    src/power.c
    src/diagnostics.c
    src/sampling.c
    src/watchdog.c
    src/battery_policy.c
    src/events.c
    src/board_io.c
)
