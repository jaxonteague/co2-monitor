cmake_minimum_required(VERSION 3.20.0)
# Sysbuild resolves the board before configuring the application image.
list(APPEND BOARD_ROOT ${CMAKE_CURRENT_LIST_DIR}/..)
# Keep custom board discovery on the same path used to open the application.
if(CMAKE_HOST_WIN32)
    cmake_path(SET BOARD_DIRECTORIES NORMALIZE
        "${CMAKE_CURRENT_LIST_DIR}/../boards/others/co2_monitor")
endif()
find_package(Sysbuild REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(sysbuild LANGUAGES)
