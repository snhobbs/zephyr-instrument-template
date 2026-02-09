#ifndef TCP_SERVER_H
#define TCP_SERVER_H

#include <zephyr/kernel.h>

#define TCP_SERVER_STACK_SIZE 2048
#define TCP_SERVER_PORT 5025 //  RAW TCP SCPI Port

#define SCPI_TCP_STACK_SIZE 512
#define SCPI_TCP_INPUT_BUFFER_SIZE 256
#define SCPI_TCP_ERROR_BUFFER_SIZE 8

#ifdef __cplusplus
extern "C" {
#endif

extern void run_scpi_tcp_server(void);

#ifdef __cplusplus
};
#endif

#endif // TCP_SERVER_H
