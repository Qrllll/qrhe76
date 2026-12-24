/* qrHE76: VIA raw-HID backend for the Hall-effect settings.
 *
 * Based on Silakka54-HE's via_he.c (Cipulot / byungyoonc, GPL-2.0-or-later), changed so that:
 *   - rows are GLOBAL matrix rows 0..5 (0-2 = left half, 3-5 = right half),
 *   - every setting is routed to the half that owns the key (he_split.c),
 *   - slow jobs (save, recalibrate, bottoming) are deferred inside he_split.c.
 *
 * Wire format (32-byte VIA report), same as VIA's custom-value commands:
 *   set: [0x07, channel(0), value_id, p0, p1, p2, p3 ...]
 *   get: [0x08, channel(0), value_id, p0, p1, ...]   -> reply has the payload filled in
 * Per-key payload: [global_row, col, value_lo, value_hi]; 8-bit values use value_lo only.
 */
#include "quantum.h"
#include "via.h"
#include "print.h"
#include "he_switch_matrix.h"
#include "he_split.h"

#ifdef VIA_ENABLE

enum via_he_ids {
    id_actuation_mode                 = 1,   // payload [mode]               (applies to both halves)
    id_mode_0_actuation_threshold     = 2,   // [row, col, lo, hi]
    id_mode_0_release_threshold       = 3,
    id_save_threshold_data            = 4,   // [0]  save both halves to EEPROM
    id_mode_1_initial_deadzone_offset = 5,
    id_mode_1_actuation_offset        = 6,   // [row, col, v]
    id_mode_1_release_offset          = 7,
    id_bottoming_calibration          = 8,   // [1] start, [0] stop+store (both halves)
    id_noise_ceiling_calibration      = 9,   // [0] recalibrate idle baseline (same as the HE_RECAL key)
    id_clear_bottoming_calibration    = 11,  // [0]
    id_toggle_live_stream             = 12,  // [0/1] on the half that is USB-connected
    id_apply_key_to_all               = 13,  // [row, col] copy that key's settings to every key on its half
    id_get_key_calib                  = 15,  // [row, col] -> [row, col, noise_lo, noise_hi, bottom_lo, bottom_hi]
    id_bottom_deadzone                = 16,
    id_recal_status                   = 17,  // get: [status] 0 running, 1 ok, 2 rejected (this half)
};

static bool locate(uint8_t grow, uint8_t col, he_half_t *half, uint8_t *lrow) {
    if (grow >= 2 * HE_MATRIX_ROWS || col >= MATRIX_COLS) return false;
    *half = (grow >= HE_MATRIX_ROWS) ? HE_HALF_RIGHT : HE_HALF_LEFT;
    *lrow = grow % HE_MATRIX_ROWS;
    return true;
}

static void set_field(uint8_t field, uint8_t *v, bool wide) {
    he_half_t half; uint8_t lrow;
    if (!locate(v[0], v[1], &half, &lrow)) return;
    he_msg_t m = { .cmd = HE_CMD_SET_FIELD, .field = field, .row = lrow, .col = v[1], .value = wide ? (uint16_t)(v[2] | (v[3] << 8)) : v[2] };
    he_reply_t r;
    if (!he_cmd_half(half, &m, &r)) uprintf("HE via: set field %u [%u,%u] failed\n", field, v[0], v[1]);
}

static void get_field(uint8_t field, uint8_t *v, bool wide) {
    he_half_t half; uint8_t lrow;
    if (!locate(v[0], v[1], &half, &lrow)) { v[2] = v[3] = 0; return; }
    he_msg_t m = { .cmd = HE_CMD_GET_FIELD, .field = field, .row = lrow, .col = v[1] };
    he_reply_t r;
    if (!he_cmd_half(half, &m, &r)) r.value = 0xFFFF;   // 0xFFFF = other half unreachable
    v[2] = r.value & 0xFF;
    if (wide) v[3] = r.value >> 8;
}

static void both(uint8_t cmd, uint16_t value) {
    he_msg_t m = { .cmd = cmd, .value = value };
    he_cmd_both(&m);
}

void via_config_set_value(uint8_t *data) {
    uint8_t id = data[0];
    uint8_t *v = &data[1];
    switch (id) {
        case id_actuation_mode: {
            he_msg_t m = { .cmd = HE_CMD_SET_FIELD, .field = HE_F_MODE, .value = v[0] };
            he_cmd_both(&m);
            both(HE_CMD_SAVE, 0);
            break;
        }
        case id_mode_0_actuation_threshold:     set_field(HE_F_M0_ACT, v, true);  break;
        case id_mode_0_release_threshold:       set_field(HE_F_M0_REL, v, true);  break;
        case id_mode_1_initial_deadzone_offset: set_field(HE_F_M1_DZ, v, true);   break;
        case id_mode_1_actuation_offset:        set_field(HE_F_M1_ACT_OFF, v, false); break;
        case id_mode_1_release_offset:          set_field(HE_F_M1_REL_OFF, v, false); break;
        case id_bottom_deadzone:                set_field(HE_F_BOTTOM_DZ, v, true);   break;
        case id_save_threshold_data:            both(HE_CMD_SAVE, 0); break;
        case id_bottoming_calibration:          both(HE_CMD_BOTTOMING, v[0] == 1 ? 1 : 0); break;
        case id_noise_ceiling_calibration:      if (v[0] == 0) he_recal_request(); break;
        case id_clear_bottoming_calibration:    if (v[0] == 0) both(HE_CMD_CLEAR_BOTTOMING, 0); break;
        case id_toggle_live_stream: {
            he_msg_t m = { .cmd = HE_CMD_LIVE_STREAM, .value = (v[0] == 1) };
            he_reply_t r;
            he_cmd_local(&m, &r);
            break;
        }
        case id_apply_key_to_all: {
            he_half_t half; uint8_t lrow;
            if (!locate(v[0], v[1], &half, &lrow)) break;
            he_msg_t m = { .cmd = HE_CMD_APPLY_ALL, .row = lrow, .col = v[1] };
            he_reply_t r;
            he_cmd_half(half, &m, &r);
            break;
        }
        default: break;
    }
}

void via_config_get_value(uint8_t *data) {
    uint8_t id = data[0];
    uint8_t *v = &data[1];
    switch (id) {
        case id_actuation_mode: {
            he_msg_t m = { .cmd = HE_CMD_GET_FIELD, .field = HE_F_MODE };
            he_reply_t r;
            he_cmd_local(&m, &r);
            v[0] = (uint8_t)r.value;
            break;
        }
        case id_mode_0_actuation_threshold:     get_field(HE_F_M0_ACT, v, true);  break;
        case id_mode_0_release_threshold:       get_field(HE_F_M0_REL, v, true);  break;
        case id_mode_1_initial_deadzone_offset: get_field(HE_F_M1_DZ, v, true);   break;
        case id_mode_1_actuation_offset:        get_field(HE_F_M1_ACT_OFF, v, false); break;
        case id_mode_1_release_offset:          get_field(HE_F_M1_REL_OFF, v, false); break;
        case id_bottom_deadzone:                get_field(HE_F_BOTTOM_DZ, v, true);   break;
        case id_get_key_calib: {
            he_half_t half; uint8_t lrow;
            if (!locate(v[0], v[1], &half, &lrow)) { v[2] = v[3] = v[4] = v[5] = 0; break; }
            he_msg_t m = { .cmd = HE_CMD_GET_CALIB, .row = lrow, .col = v[1] };
            he_reply_t r;
            if (!he_cmd_half(half, &m, &r)) { r.value = 0xFFFF; r.value2 = 0xFFFF; }
            v[2] = r.value & 0xFF;  v[3] = r.value >> 8;
            v[4] = r.value2 & 0xFF; v[5] = r.value2 >> 8;
            break;
        }
        case id_recal_status: {
            he_msg_t m = { .cmd = HE_CMD_GET_RECAL_STATUS };
            he_reply_t r;
            he_cmd_local(&m, &r);
            v[0] = (uint8_t)r.value;
            break;
        }
        default: break;
    }
}

void via_custom_value_command_kb(uint8_t *data, uint8_t length) {
    uint8_t *command_id        = &(data[0]);
    uint8_t *channel_id        = &(data[1]);
    uint8_t *value_id_and_data = &(data[2]);

    if (*channel_id == id_custom_channel) {
        switch (*command_id) {
            case id_custom_set_value: via_config_set_value(value_id_and_data); break;
            case id_custom_get_value: via_config_get_value(value_id_and_data); break;
            case id_custom_save:      break;   // saving is explicit (id_save_threshold_data)
            default: *command_id = id_unhandled; break;
        }
        return;
    }
    *command_id = id_unhandled;
}

#endif  // VIA_ENABLE
