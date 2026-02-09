#pragma once

#include "scpi/scpi.h"

#define COMPANY "Hobbs ElectroOptics"
#define BOARD_IDENTITY CONFIG_BOARD CONFIG_BOARD_REVISION

#ifdef __cplusplus
extern "C" {
#endif

extern const scpi_command_t *g_scpi_commands_table;

#ifdef __cplusplus
};
#endif
