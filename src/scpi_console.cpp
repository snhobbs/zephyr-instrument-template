#include "scpi_console.hpp"
#include "scpi.hpp"
#include <array>
#include <cstdio>
#include <iostream>
#include <limits>
#include <scpi/scpi.h>
#include <span>
#include <zephyr/app_version.h>
#include <zephyr/console/console.h>

static size_t SCPI_Write(scpi_t *context, const char *data, size_t len) {
  /*
   * uart or tcp output
   */
  // std::array<char, 1024> buff{};
  // snprintf(buff.data(), buff.size(), "%s", data);
  console_write(NULL, data, len);
  // printk("%s", data);
  // printk("\r\n%s", data);
  return SCPI_RES_OK;
}

static int SCPI_Error(scpi_t *context, int_fast16_t err) {
  std::array<char, 32> buff{};
  snprintf(buff.data(), buff.size(), "SCPI Error: %d\r\n", err);
  console_write(NULL, buff.data(), buff.size());
  return SCPI_RES_OK;
}

static scpi_result_t SCPI_Control(scpi_t *context, scpi_ctrl_name_t ctrl,
                                  scpi_reg_val_t val) {

  std::array<char, 32> buff{};
  snprintf(buff.data(), buff.size(), "SCPI Control: %d\r\n", val);
  console_write(NULL, buff.data(), buff.size());
  return SCPI_RES_OK;
}

static scpi_result_t SCPI_Reset(scpi_t *context) { return SCPI_RES_OK; }
static scpi_result_t SCPI_Flush(scpi_t *context) { return SCPI_RES_OK; }

K_THREAD_STACK_DEFINE(scpi_stack, 512);
struct k_thread scpi_thread_data;

static std::array<uint8_t, 256> scpi_input_buffer{};
static std::array<scpi_error_t, 8> scpi_error_buffer{};
static ScpiInterfaceContainer scpi_interface(
    {COMPANY, BOARD_IDENTITY, APP_VERSION_EXTENDED_STRING, ""},
    {scpi_commands_table.data(), scpi_commands_table.size()},
    {scpi_input_buffer.data(), scpi_input_buffer.size()},
    {scpi_error_buffer.data(), scpi_error_buffer.size()},
    {SCPI_Error, SCPI_Write, SCPI_Control, SCPI_Flush, SCPI_Reset});

static void scpi_input_thread(void *arg1, void *arg2, void *arg3) {
  ARG_UNUSED(arg1);
  ARG_UNUSED(arg2);
  ARG_UNUSED(arg3);

  while (true) {
    const auto value = console_getchar();
    if (value >= 0) {
      const char ch = static_cast<char>(value);
      scpi_interface.input(&ch, 1);
    } else {
      k_sleep(K_MSEC(1));
    }
  }
}

void start_scpi_thread() {
  k_thread_create(&scpi_thread_data, scpi_stack,
                  K_THREAD_STACK_SIZEOF(scpi_stack), scpi_input_thread, NULL,
                  NULL, NULL, K_LOWEST_APPLICATION_THREAD_PRIO, 0, K_NO_WAIT);
}
