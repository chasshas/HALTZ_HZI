# haltz_esp: HALTZ helpers for the two ESP-IDF boards (cpu-s3, io-esp32) only. Listed in their
# EXTRA_COMPONENT_DIRS next to haltz_proto. Not built on the PC: the logic it drives
# (haltz/softlink.h, haltz/linkrate.h) is platform-free and tested there.
idf_component_register(SRCS "haltz_esp_uart.c"
                       INCLUDE_DIRS "include"
                       REQUIRES haltz_proto esp_driver_uart esp_driver_gpio esp_timer esp_rom)
