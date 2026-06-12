idf_component_register(SRCS "main.c"
                       INCLUDE_DIRS "."
                       REQUIRES ble_hid
                       PRIV_REQUIRES nvs_flash spi_flash
                                     app_config storage wifi_manager
                                     mqtt_bemfa web_server app_logic board_hw)
