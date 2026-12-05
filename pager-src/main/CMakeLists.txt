idf_component_register(SRCS "pager_main.c" "conncomm.c"
                       PRIV_REQUIRES spi_flash nvs_flash esp_wifi
                       INCLUDE_DIRS "include")
