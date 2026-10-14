cmake_minimum_required(VERSION 3.20.0)
# Sysbuild resolves the board before configuring the application image.
list(APPEND BOARD_ROOT ${CMAKE_CURRENT_LIST_DIR}/..)
find_package(Sysbuild REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(sysbuild LANGUAGES)
