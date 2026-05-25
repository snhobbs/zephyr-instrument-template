#pragma once

#include "scpi/scpi.h"

#define COMPANY        CONFIG_APP_SCPI_COMPANY
#define BOARD_IDENTITY CONFIG_APP_SCPI_BOARD_IDENTITY

#ifdef __cplusplus
extern "C" {
#endif

extern const scpi_command_t *g_scpi_commands_table;

#ifdef __cplusplus
};
#endif
