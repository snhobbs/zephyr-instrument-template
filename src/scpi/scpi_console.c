#include "scpi_console.h"
#include "scpi_commands.h"
#include <scpi/scpi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/app_version.h>
#include <zephyr/console/console.h>

static size_t SCPI_Write(scpi_t *context, const char *data, size_t len) {
  ARG_UNUSED(context);
  console_write(NULL, data, len);
  return SCPI_RES_OK;
}

static int SCPI_Error(scpi_t *context, int_fast16_t err) {
  ARG_UNUSED(context);
  char buff[32];
  const int length =
      snprintf(buff, ARRAY_SIZE(buff), "SCPI Error: %d\r\n", err);
  console_write(NULL, buff, length);
  return SCPI_RES_OK;
}

static scpi_result_t SCPI_Control(scpi_t *context, scpi_ctrl_name_t ctrl,
                                  scpi_reg_val_t val) {

  ARG_UNUSED(context);
  ARG_UNUSED(ctrl);

  char buff[32];
  const int length =
      snprintf(buff, ARRAY_SIZE(buff), "SCPI Control: %d\r\n", val);
  console_write(NULL, buff, length);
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

/*
 *
 * Instance
 *
 */

#define SCPI_CONSOLE_STACK_SIZE 512
#define SCPI_CONSOLE_INPUT_BUFFER_SIZE 256
#define SCPI_CONSOLE_ERROR_QUEUE_SIZE 8

K_THREAD_STACK_DEFINE(scpi_stack, SCPI_CONSOLE_STACK_SIZE)

struct k_thread scpi_thread_data;

static uint8_t scpi_input_buffer[SCPI_CONSOLE_INPUT_BUFFER_SIZE];
static scpi_error_t scpi_error_queue[SCPI_CONSOLE_ERROR_QUEUE_SIZE];
static scpi_interface_t scpi_interface = {.error = SCPI_Error,
                                          .write = SCPI_Write,
                                          .control = SCPI_Control,
                                          .flush = SCPI_Flush,
                                          .reset = SCPI_Reset};
static scpi_t scpi_context;

#define ARRAY_LENGTH(x) (sizeof(x) / sizeof((x)[0]))

static void scpi_input_thread(void *arg1, void *arg2, void *arg3) {
  ARG_UNUSED(arg1);
  ARG_UNUSED(arg2);
  ARG_UNUSED(arg3);

  while (true) {
    const int value = console_getchar();
    if (value >= 0) {
      const char ch = (char)(value);
      SCPI_Input(&scpi_context, &ch, 1);
    } else {
      k_sleep(K_MSEC(1));
    }
  }
}

static void scpi_init(void) {
  SCPI_Init(&scpi_context, g_scpi_commands_table, &scpi_interface,
            scpi_units_def, COMPANY, BOARD_IDENTITY,
            APP_VERSION_EXTENDED_STRING, "", scpi_input_buffer,
            ARRAY_SIZE(scpi_input_buffer), scpi_error_queue,
            ARRAY_SIZE(scpi_error_queue));
}

void start_scpi_thread(void) {
  scpi_init();
  k_thread_create(&scpi_thread_data, scpi_stack,
                  K_THREAD_STACK_SIZEOF(scpi_stack), scpi_input_thread, NULL,
                  NULL, NULL, K_LOWEST_APPLICATION_THREAD_PRIO, 0, K_NO_WAIT);
}
