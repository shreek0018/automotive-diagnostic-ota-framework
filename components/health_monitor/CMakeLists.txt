idf_component_register(SRCS "src/watchdog_task.c" "src/health_task.c"
                        INCLUDE_DIRS "include"
                        PRIV_REQUIRES freertos app_update esp_partition)