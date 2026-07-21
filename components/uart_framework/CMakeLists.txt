idf_component_register(SRCS "src/uart_task.c" "src/uart_driver.c" "src/uart_parser.c" "src/crc16.c"
                        INCLUDE_DIRS "include"
                        PRIV_INCLUDE_DIRS "src"
                        PRIV_REQUIRES freertos driver can_uds health_monitor)