#include "scpi_tcp.h"
#include "scpi_commands.h"
#include <string.h>
#include <zephyr/app_version.h>
#include <zephyr/kernel.h>
#include <zephyr/net/net_ip.h>
#include <zephyr/net/socket.h>

#include <zephyr/net/net_if.h>
#include <zephyr/net/net_mgmt.h>

#include <stdio.h>
#include <stdlib.h>

size_t SCPI_Write(scpi_t *context, const char *data, size_t len) {
  if (context->user_context != NULL) {
    int client =
        *(int *)context->user_context; // Get the client socket from the context
    return zsock_send(client, data, len, 0); // Send data to the client
  }
  return 0;
}

int SCPI_Error(scpi_t *context, int_fast16_t err) {
  (void)context;
  printk("**ERROR: %d, \"%s\"\r\n", (int16_t)err, SCPI_ErrorTranslate(err));
  return 0;
}

scpi_result_t SCPI_Control(scpi_t *context, scpi_ctrl_name_t ctrl,
                           scpi_reg_val_t val) {
  (void)context;

  if (SCPI_CTRL_SRQ == ctrl) {
    printk("**SRQ: 0x%X (%d)\r\n", val, val);
  } else {
    printk("**CTRL %02x: 0x%X (%d)\r\n", ctrl, val, val);
  }
  return SCPI_RES_OK;
}

static scpi_result_t SCPI_Reset(scpi_t *context) {
  ARG_UNUSED(context);
  return SCPI_RES_OK;
}
static scpi_result_t SCPI_Flush(scpi_t *context) {
  ARG_UNUSED(context);
  return SCPI_RES_OK;
}

#define SCPI_TCP_STACK_SIZE 512
#define SCPI_TCP_INPUT_BUFFER_SIZE 256
#define SCPI_TCP_ERROR_QUEUE_SIZE 8

static uint8_t scpi_input_buffer[SCPI_TCP_ERROR_BUFFER_SIZE];
static scpi_error_t scpi_error_queue_data[SCPI_TCP_ERROR_QUEUE_SIZE];
static scpi_interface_t scpi_interface = {SCPI_Error, SCPI_Write, SCPI_Control,
                                          SCPI_Flush, SCPI_Reset};
static scpi_t scpi_context;

void scpi_init(void) {
  SCPI_Init(&scpi_context, g_scpi_commands_table, &scpi_interface,
            scpi_units_def, COMPANY, BOARD_IDENTITY,
            APP_VERSION_EXTENDED_STRING, "", scpi_input_buffer,
            ARRAY_SIZE(scpi_input_buffer), scpi_error_queue_data,
            ARRAY_SIZE(scpi_error_queue_data));
}

void run_scpi_tcp_server(void) {
  int sock, client;
  struct sockaddr_in addr;
  char buffer[256];
  int ret;
  sock = zsock_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (sock < 0) {
    printk("Failed to create socket\n");
    return;
  }
  memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_port = htons(TCP_SERVER_PORT);
  addr.sin_addr.s_addr = htonl(INADDR_ANY);

  if (zsock_bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
    printk("Failed to bind socket\n");
    zsock_close(sock);
    return;
  }

  if (zsock_listen(sock, 1) < 0) {
    printk("Failed to listen on socket\n");
    zsock_close(sock);
    return;
  }

  printk("TCP server listening on port %d\n", TCP_SERVER_PORT);

  while (1) {
    client = zsock_accept(sock, NULL, NULL);
    if (client < 0) {
      printk("Failed to accept connection\n");
      continue;
    }
    // Set the client socket as the user context for SCPI
    scpi_context.user_context = &client;
    while (1) {
      ret = zsock_recv(client, buffer, sizeof(buffer), 0);
      if (ret <= 0) {
        break;
      }
      // Pass the received command to libscpi
      SCPI_Input(&scpi_context, buffer, ret);
      // Yield periodically to allow other threads to run
      k_yield(); // This gives other threads a chance to execute
    }
    zsock_close(client);
  }
}
