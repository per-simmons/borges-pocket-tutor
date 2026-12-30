idf_component_register(SRCS "main.c" "wifi.c" "board.c" "media.c" "face.c" "controls.c" INCLUDE_DIRS "."
                       PRIV_REQUIRES esp_wifi esp_netif esp_event nvs_flash esp_http_client
                                     mbedtls json esp_driver_gpio esp_driver_spi esp_driver_i2c esp_lcd esp_timer)
if(CONFIG_BORGES_CHARACTER)
    if(CONFIG_BORGES_FACE)
        target_add_binary_data(${COMPONENT_LIB} "frames_face.bin" BINARY)
    else()
        target_add_binary_data(${COMPONENT_LIB} "frames.bin" BINARY)
    endif()
endif()
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_codec_dev_write" "-Wl,--wrap=esp_codec_dev_read")
