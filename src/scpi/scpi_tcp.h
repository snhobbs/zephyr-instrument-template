#ifndef SCPI_TCP_H
#define SCPI_TCP_H

#include <zephyr/kernel.h>

#define TCP_SERVER_STACK_SIZE 4096
#define TCP_SERVER_PORT       5025  /* standard SCPI raw TCP port */

#ifdef __cplusplus
extern "C" {
#endif

void start_scpi_tcp_server(void);

#ifdef __cplusplus
}
#endif

#endif /* SCPI_TCP_H */
