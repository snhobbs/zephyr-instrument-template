/*
 * Copyright (c) 2025 ElectroOptical Innovations. All Rights Reserved.
 * scpi.c
 * Structure
 * + Forward declarations
 * + Table
 * + Functions
 * */

#include "scpi_commands.h"
#include <limits.h>
#include <scpi/scpi.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#if CONFIG_RETENTION_BOOT_MODE
#include <zephyr/retention/bootmode.h>
#include <zephyr/sys/reboot.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Helper Macros ---- */
#define SCPI_DEF_SETTER(name, setter)                                          \
  static void setter(uint32_t value) { (void)value; }                          \
  static scpi_result_t SCPI_Set_##name(scpi_t *context) {                      \
    uint32_t value;                                                            \
    if (!SCPI_ParamUInt32(context, &value, TRUE)) {                            \
      return SCPI_RES_ERR;                                                     \
    }                                                                          \
    setter(value);                                                             \
    return SCPI_RES_OK;                                                        \
  }

#define SCPI_DEF_GETTER(name, getter)                                          \
  static uint32_t getter(void) { return 0; }                                   \
  static scpi_result_t SCPI_Get_##name(scpi_t *context) {                      \
    SCPI_ResultUInt32(context, getter());                                      \
    return SCPI_RES_OK;                                                        \
  }

#define SCPI_DEF_BOOL_SETTER(name, setter)                                     \
  static void setter(bool value) { (void)value; }                              \
  static scpi_result_t SCPI_Set_##name(scpi_t *context) {                      \
    scpi_bool_t value;                                                         \
    if (!SCPI_ParamBool(context, &value, TRUE)) {                              \
      return SCPI_RES_ERR;                                                     \
    }                                                                          \
    setter(value);                                                             \
    return SCPI_RES_OK;                                                        \
  }

#define SCPI_DEF_BOOL_GETTER(name, getter)                                     \
  static scpi_bool_t getter(void) { return FALSE; }                            \
  static scpi_result_t SCPI_Get_##name(scpi_t *context) {                      \
    SCPI_ResultBool(context, getter());                                        \
    return SCPI_RES_OK;                                                        \
  }

/* ---- Concrete bindings ---- */
SCPI_DEF_SETTER(Vbtx, set_txdac)
SCPI_DEF_GETTER(Vbtx, get_txdac)

SCPI_DEF_SETTER(Vbrx, set_rxdac)
SCPI_DEF_GETTER(Vbrx, get_rxdac)

SCPI_DEF_SETTER(Slbias, set_slbias)
SCPI_DEF_GETTER(Slbias, get_slbias)

SCPI_DEF_SETTER(Sbbias, set_sbbias)
SCPI_DEF_GETTER(Sbbias, get_sbbias)

SCPI_DEF_SETTER(Da, set_da)
SCPI_DEF_GETTER(Da, get_da)

SCPI_DEF_SETTER(Db, set_db)
SCPI_DEF_GETTER(Db, get_db)

SCPI_DEF_BOOL_SETTER(vtdr_enable, set_vtdr_enable)
SCPI_DEF_BOOL_GETTER(vtdr_enable, get_vtdr_enable)

SCPI_DEF_BOOL_SETTER(v3p6r_enable, set_v3p6r_enable)
SCPI_DEF_BOOL_GETTER(v3p6r_enable, get_v3p6r_enable)

SCPI_DEF_SETTER(npoints, set_npoints)
SCPI_DEF_GETTER(npoints, get_npoints)

SCPI_DEF_SETTER(naverages, set_naverages)
SCPI_DEF_GETTER(naverages, get_naverages)

SCPI_DEF_SETTER(istart, set_istart)
SCPI_DEF_GETTER(istart, get_istart)

SCPI_DEF_SETTER(npulses, set_npulses)
SCPI_DEF_GETTER(npulses, get_npulses)

SCPI_DEF_SETTER(a, set_a)
SCPI_DEF_GETTER(a, get_a)

SCPI_DEF_SETTER(rc, set_rc)
SCPI_DEF_GETTER(rc, get_rc)

SCPI_DEF_SETTER(b, set_b)
SCPI_DEF_GETTER(b, get_b)

SCPI_DEF_SETTER(m, set_m)
SCPI_DEF_GETTER(m, get_m)

SCPI_DEF_SETTER(spacing, set_spacing)
SCPI_DEF_GETTER(spacing, get_spacing)

SCPI_DEF_BOOL_GETTER(is_calibrated, get_is_calibrated)
SCPI_DEF_BOOL_SETTER(echo, set_echo)

SCPI_DEF_GETTER(v3p6t, get_v3p6t)
SCPI_DEF_GETTER(imon, get_imon)
SCPI_DEF_GETTER(v5p0, get_v5p0)
SCPI_DEF_GETTER(v3p6r, get_v3p6r)
SCPI_DEF_GETTER(vtemp, get_vtemp)
SCPI_DEF_GETTER(vp, get_vp)
SCPI_DEF_GETTER(vsample, get_vsample)
SCPI_DEF_GETTER(visp, get_visp)

static void set_stop(const bool stop) {}
static void set_quiet(const bool quiet) {}

static scpi_result_t SCPI_Set_stop(scpi_t *context) {
  scpi_bool_t stop_value;
  if (!SCPI_ParamBool(context, &stop_value, TRUE)) {
    return SCPI_RES_ERR;
  }
  set_stop(stop_value);
  scpi_bool_t quiet_value;
  if (SCPI_ParamBool(context, &quiet_value, FALSE)) {
    set_quiet(quiet_value);
  }

  return SCPI_RES_OK;
}

static const char *compile_date_ = __DATE__;

static scpi_result_t SCPI_Get_compile_date(scpi_t *context) {
  SCPI_ResultText(context, compile_date_);
  return SCPI_RES_OK;
}

/* Enter MCUboot DFU/serial-recovery mode via retention boot mode register.
 * After reboot the board enters MCUboot's serial recovery (SMP over USB-CDC)
 * and, if CONFIG_BOOT_USB_DFU_WAIT is set, also waits for dfu-util. */
static void set_dfu(void) {
#if CONFIG_RETENTION_BOOT_MODE
  bootmode_set(BOOT_MODE_TYPE_BOOTLOADER);
  sys_reboot(SYS_REBOOT_WARM);
#endif
}

static scpi_result_t SCPI_Set_dfu(scpi_t *context) {
  static const scpi_choice_def_t dfu_code_[] = {{"BEEF", 0},
                                                SCPI_CHOICE_LIST_END};

  int32_t index = INT32_MAX;

  const scpi_bool_t choice_found =
      SCPI_ParamChoice(context, dfu_code_, &index, FALSE);

  if (!choice_found) {
    return SCPI_RES_ERR;
  }
  set_dfu();
  return SCPI_RES_OK;
}

static const scpi_choice_def_t programmable_calibration_slots_[] = {
    {"A1", 1}, {"A2", 2}, {"B1", 4},           {"B2", 5},
    {"C1", 7}, {"C2", 8}, SCPI_CHOICE_LIST_END};

static const scpi_choice_def_t calibration_slots_[] = {
    {"A0", 0}, {"A1", 1}, {"A2", 2}, {"B0", 3}, {"B1", 4},
    {"B2", 5}, {"C0", 6}, {"C1", 7}, {"C2", 8}, SCPI_CHOICE_LIST_END};

static scpi_result_t SCPI_Set_store_calibration(scpi_t *context) {
  int32_t value = 0;

  if (!SCPI_ParamChoice(context, programmable_calibration_slots_, &value,
                        TRUE)) {
    return SCPI_RES_ERR;
  }
  return SCPI_RES_OK;
}

static scpi_result_t SCPI_Set_recall_calibration(scpi_t *context) {
  int32_t value = 0;

  if (!SCPI_ParamChoice(context, calibration_slots_, &value, TRUE)) {
    return SCPI_RES_ERR;
  }
  return SCPI_RES_OK;
}

static scpi_result_t SCPI_Set_timing_params(scpi_t *context) {
  float values[4];
  size_t i;

  for (i = 0; i < 4; i++) {
    if (!SCPI_ParamFloat(context, &values[i], TRUE)) {
      return SCPI_RES_ERR;
    }
  }
  set_a(values[0]);
  set_rc(values[1]);
  set_b(values[2]);
  set_m(values[3]);
  return SCPI_RES_OK;
}

static scpi_result_t SCPI_Get_timing_params(scpi_t *context) {
  float values[4];
  values[0] = get_a();
  values[1] = get_rc();
  values[2] = get_b();
  values[3] = get_m();

  SCPI_ResultArrayFloat(context, values, 4, SCPI_FORMAT_ASCII);
  return SCPI_RES_OK;
}

typedef struct {
  float a;
  float rc;
  float b;
  float m;
} TimingParameters;

typedef struct {
  uint32_t spacing_ps;
  float rc;
  uint32_t npoints;
  uint32_t i_start;
  TimingParameters calibration;
} MeasurementParameters;

static scpi_result_t SCPI_Get_rxdac_points(scpi_t *context) {
  MeasurementParameters params = {10, 100, 1000, 100, {1, 2, 3, 4}};
  const TimingParameters cal = params.calibration;
  const float rc_step = cal.rc / (float)params.spacing_ps;
  size_t i;

  for (i = 0; i < params.npoints; i++) {
    const float dac = 1.2345f;
    /* calc_dac_point<float>(i + params.i_start, cal.a, rc_step, cal.b, cal.m);
     */
    SCPI_ResultFloat(context, dac);
  }
  return SCPI_RES_OK;
}

static scpi_result_t SCPI_Get_help(scpi_t *context);

#define DEF_GET_COMMAND(arg, name) {arg, SCPI_Get_##name, 0}
#define DEF_SET_COMMAND(arg, name) {arg, SCPI_Set_##name, 0}

static const scpi_command_t scpi_commands_table[] = {
    /* IEEE Mandated Commands (SCPI std V1999.0 4.1.1) */
    {"*ESE", SCPI_CoreEse, 0},
    {"*ESE?", SCPI_CoreEseQ, 0},
    {"*ESR?", SCPI_CoreEsrQ, 0},
    {"*IDN?", SCPI_CoreIdnQ, 0},
    {"*OPC", SCPI_CoreOpc, 0},
    {"*OPC?", SCPI_CoreOpcQ, 0},
    {"*RST", SCPI_CoreRst, 0},
    {"*SRE", SCPI_CoreSre, 0},
    {"*SRE?", SCPI_CoreSreQ, 0},
    {"*STB?", SCPI_CoreStbQ, 0},
    {"*TST?", SCPI_CoreTstQ, 0},
    {"*WAI", SCPI_CoreWai, 0},
    DEF_SET_COMMAND("*SAV", store_calibration),
    DEF_SET_COMMAND("*RCL", recall_calibration),
    DEF_SET_COMMAND("Echo", echo),
    DEF_SET_COMMAND("STOP", stop),
    DEF_GET_COMMAND("HELP", help),
    DEF_GET_COMMAND("HELP?", help),

    DEF_GET_COMMAND("DATE?", compile_date),
    /* DFU / firmware update — reboots into MCUboot serial recovery + USB DFU.
     * Both "DFU" (legacy) and "SYSTem:UPdate" are accepted.
     * Requires the magic parameter "BEEF" as confirmation:
     *   DFU BEEF      or      SYST:UPD BEEF  */
    DEF_SET_COMMAND("DFU", dfu),
    DEF_SET_COMMAND("SYSTem:UPdate", dfu),
    DEF_GET_COMMAND("VTDR?", v3p6t),
    DEF_GET_COMMAND("IMON?", imon),
    DEF_GET_COMMAND("V5?", v5p0),
    DEF_GET_COMMAND("VREF?", v3p6r),
    DEF_GET_COMMAND("TEMP?", vtemp),
    DEF_GET_COMMAND("VIN?", vp),
    DEF_GET_COMMAND("VSAMP?", vsample),
    DEF_GET_COMMAND("VISP?", visp),

    DEF_GET_COMMAND("MEASure:ADC:V5?", v5p0),
    DEF_GET_COMMAND("MEASure:ADC:VREF?", v3p6r),
    DEF_GET_COMMAND("MEASure:ADC:TEMP?", vtemp),
    DEF_GET_COMMAND("MEASure:ADC:VIN?", vp),
    DEF_GET_COMMAND("MEASure:ADC:VSAMP?", vsample),
    DEF_GET_COMMAND("MEASure:ADC:VISP?", visp),

    DEF_GET_COMMAND("MEASure:VOLTs:V5?", v5p0),
    DEF_GET_COMMAND("MEASure:VOLTs:VREF?", v3p6r),
    DEF_GET_COMMAND("MEASure:VOLTs:TEMP?", vtemp),
    DEF_GET_COMMAND("MEASure:VOLTs:VIN?", vp),
    DEF_GET_COMMAND("MEASure:VOLTs:VSAMP?", vsample),
    DEF_GET_COMMAND("MEASure:VOLTs:VISP?", visp),

    DEF_GET_COMMAND("MEASure:TEMPerature[:TEMP]?", vtemp),
    DEF_GET_COMMAND("MEASure:CURRent:IMON?", imon),

    DEF_SET_COMMAND("VTX", Vbtx),
    DEF_GET_COMMAND("VTX?", Vbtx),
    DEF_SET_COMMAND("VRX", Vbrx),
    DEF_GET_COMMAND("VRX?", Vbrx),
    DEF_SET_COMMAND("SLbias", Slbias),
    DEF_GET_COMMAND("SLbias?", Slbias),
    DEF_SET_COMMAND("SBbias", Sbbias),
    DEF_GET_COMMAND("SBbias?", Sbbias),
    DEF_SET_COMMAND("DA", Da),
    DEF_GET_COMMAND("DA?", Da),
    DEF_SET_COMMAND("DB", Db),
    DEF_GET_COMMAND("DB?", Db),
    DEF_SET_COMMAND("POWer[:ENable]", vtdr_enable),
    DEF_GET_COMMAND("POWer[:ENable]?", vtdr_enable),
    DEF_SET_COMMAND("VREF:ENable", v3p6r_enable),
    DEF_GET_COMMAND("VREF:ENable?", v3p6r_enable),
    DEF_SET_COMMAND("AVG", naverages),
    DEF_GET_COMMAND("AVG?", naverages),
    DEF_SET_COMMAND("PULSES", npulses),
    DEF_GET_COMMAND("PULSES?", npulses),

    DEF_SET_COMMAND("ISTART", istart),
    DEF_GET_COMMAND("ISTART?", istart),
    DEF_SET_COMMAND("RESolution", spacing),
    DEF_GET_COMMAND("RESolution?", spacing),
    DEF_SET_COMMAND("POINTS", npoints),
    DEF_GET_COMMAND("POINTS?", npoints),
    DEF_GET_COMMAND("CALibrated?", is_calibrated),
    DEF_GET_COMMAND("TIMing:CALibrated?", is_calibrated),
    DEF_SET_COMMAND("TIMing:ISTART", istart),
    DEF_GET_COMMAND("TIMing:ISTART?", istart),
    DEF_SET_COMMAND("TIMing:RESolution", spacing),
    DEF_GET_COMMAND("TIMing:RESolution?", spacing),
    DEF_SET_COMMAND("TIMing:POINTS", npoints),
    DEF_GET_COMMAND("TIMing:POINTS?", npoints),
    DEF_SET_COMMAND("TIMing:Amplitude", a),
    DEF_GET_COMMAND("TIMing:Amplitude?", a),
    DEF_SET_COMMAND("TIMing", timing_params),
    DEF_GET_COMMAND("TIMing?", timing_params),
    DEF_SET_COMMAND("TIMing:RC", rc),
    DEF_GET_COMMAND("TIMing:RC?", rc),
    DEF_SET_COMMAND("TIMing:B", b),
    DEF_GET_COMMAND("TIMing:B?", b),
    DEF_SET_COMMAND("TIMing:M", m),
    DEF_GET_COMMAND("TIMing:M?", m),
    DEF_GET_COMMAND("TIMing:RXdac?", rxdac_points),
    DEF_GET_COMMAND("RXdac?", rxdac_points),
    SCPI_CMD_LIST_END};

const scpi_command_t *g_scpi_commands_table = scpi_commands_table;

const size_t scpi_commands_table_size =
    sizeof(scpi_commands_table) / sizeof(scpi_commands_table[0]);

static scpi_result_t SCPI_Get_help(scpi_t *context) {
  size_t i = 0;

  for (i = 0; i < scpi_commands_table_size; i++) {
    if (scpi_commands_table[i].pattern) {
      SCPI_ResultText(context, scpi_commands_table[i].pattern);
    }
  }

  context->interface->write(context, "\r\n", 2);
  return SCPI_RES_OK;
}

#ifdef __cplusplus
}
#endif
