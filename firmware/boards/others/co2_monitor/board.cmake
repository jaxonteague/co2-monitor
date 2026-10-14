# Use the project's SEGGER J-Link EDU Mini over SWD at a conservative speed.
board_runner_args(jlink "--device=nRF52832_xxAA" "--speed=1000")
include(${ZEPHYR_BASE}/boards/common/jlink.board.cmake)
