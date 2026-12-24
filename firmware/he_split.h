#pragma once
/* Split-half command channel for the Hall-effect settings.
 *
 * Each half owns the settings (and EEPROM copy) of its own keys. The master half sends small
 * commands to the slave over QMK's split RPC; the slave applies them to its own he_config.
 * Everything here is idempotent, so a retried transaction does no harm.
 *
 * Coordinates are LOCAL to a half: row 0..2, col 0..15 (the same numbers as in config.h masks).
 * To go from the global QMK matrix row used by the keymap/VIA: half = row >= 3, local row = row % 3.
 */
#include <stdint.h>
#include <stdbool.h>

typedef enum { HE_HALF_LEFT = 0, HE_HALF_RIGHT = 1 } he_half_t;

typedef enum {
    HE_CMD_NONE = 0,
    HE_CMD_SET_FIELD,    // field, row, col, value
    HE_CMD_GET_FIELD,    // field, row, col          -> reply.value
    HE_CMD_GET_CALIB,    // row, col                 -> reply.value = noise ceiling, reply.value2 = bottoming reading
    HE_CMD_APPLY_ALL,    // row, col                 copy that key's settings to every key on the half
    HE_CMD_LIVE_STREAM,  // value 0/1
    HE_CMD_SAVE,         // deferred: write per-key settings to this half's EEPROM
    HE_CMD_NOISE_RECAL,  // deferred: re-measure noise ceiling (idle baseline) and re-derive thresholds
    HE_CMD_BOTTOMING,    // value 1 = start, 0 = stop and store (deferred)
    HE_CMD_GET_RECAL_STATUS,  // -> reply.value: 0 = running/never run, 1 = last recalibration ok, 2 = last one rejected
    HE_CMD_CLEAR_BOTTOMING,   // deferred: forget saved bottoming readings (back to the assumed bottom)
} he_cmd_t;

typedef enum {
    HE_F_M0_ACT,      // APC actuation (raw 0..1023)
    HE_F_M0_REL,      // APC release
    HE_F_M1_DZ,       // rapid trigger initial deadzone
    HE_F_M1_ACT_OFF,  // rapid trigger actuation offset
    HE_F_M1_REL_OFF,  // rapid trigger release offset
    HE_F_BOTTOM_DZ,   // bottom deadzone
    HE_F_MODE,        // actuation mode, 0 = APC, 1 = rapid trigger (one per half)
} he_field_t;

typedef struct __attribute__((packed)) {
    uint8_t  cmd;
    uint8_t  field;
    uint8_t  row;
    uint8_t  col;
    uint16_t value;
} he_msg_t;

typedef struct __attribute__((packed)) {
    uint8_t  ok;
    uint16_t value;
    uint16_t value2;
} he_reply_t;

he_half_t he_this_half(void);
bool      he_cmd_local(const he_msg_t *m, he_reply_t *r);                 // run on THIS half
bool      he_cmd_half(he_half_t half, const he_msg_t *m, he_reply_t *r);  // this half, or the other one over the link (master only)
bool      he_cmd_both(const he_msg_t *m);                                 // this half, then the other half

void he_split_init(void);  // call from keyboard_post_init_kb()
void he_split_task(void);  // call from housekeeping_task_kb()

// ---- recalibration -------------------------------------------------------------------------
// Custom keycode: press it (anywhere, any layer) and RELEASE it; ~0.5 s later both halves re-measure
// their idle baseline. Retries by itself while a key is held down or the readings are still moving.
#define HE_RECAL QK_KB_0
void he_recal_request(void);    // what the keycode calls (master only)
void he_apply_calibration(void);  // (re)derive bottoms + all rescaled thresholds from noise_ceiling / EEPROM