idf_component_register(SRCS "board_hw.c"
                       INCLUDE_DIRS "include"
                       REQUIRES app_config storage wifi_manager mqtt_bemfa driver esp_event web_server)
