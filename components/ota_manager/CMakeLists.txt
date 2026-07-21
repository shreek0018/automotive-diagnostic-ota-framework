idf_component_register(SRCS "src/ota_task.c"
                        INCLUDE_DIRS "include"
                        PRIV_REQUIRES freertos app_update esp_partition uart_framework)