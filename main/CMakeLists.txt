idf_component_register(SRCS "main.c" "axp313a.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES esp_driver_i2c esp_timer)
