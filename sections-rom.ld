/* SPDX-License-Identifier: Apache-2.0 */
/*
 * sections-rom.ld — per-service HTTP resource descriptor sections.
 *
 * Each HTTP_SERVICE_DEFINE() requires a matching ITERABLE_SECTION_ROM() here
 * so the linker emits the _http_resource_desc_<service>_list_start/end symbols
 * that HTTP_RESOURCE_DEFINE() entries are collected into.
 */

#include <zephyr/linker/iterable_sections.h>

ITERABLE_SECTION_ROM(http_resource_desc_scpi_http_svc, Z_LINK_ITERABLE_SUBALIGN)
