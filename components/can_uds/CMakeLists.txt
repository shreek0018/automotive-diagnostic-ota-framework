idf_component_register(SRCS "src/can_task.c" "src/twai_driver.c" "src/uds_handler.c"
                        INCLUDE_DIRS "include"
                        PRIV_INCLUDE_DIRS "src"
                        PRIV_REQUIRES freertos driver nvs_flash esp_timer esp_system health_monitor)