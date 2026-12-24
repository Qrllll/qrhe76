#include "quantum.h"
#include "transactions.h"
#include "split_util.h"
#include "print.h"
#include "atomic_util.h"
#include "matrix.h"
#include "timer.h"
#include "he_switch_matrix.h"
#include "he_split.h"

bool he_key_present(uint8_t row, uint8_t col);   // he_switch_matrix.c

#define P_SAVE        0x01
#define P_RECAL       0x02
#define P_BOTTOM_STOP 0x04
#define P_APPLY_ALL   0x08
#define P_CLEAR_BOTTOM 0x10
static volatile uint8_t pending = 0;
static volatile uint8_t apply_row, apply_col;
static volatile uint8_t recal_status = 0;   // 0 = running/never, 1 = ok, 2 = rejected

// Max (highest - lowest) reading allowed on any key during the baseline measurement. More than this means
// something is still moving (a finger, halves being slid), so the result is thrown away and retried.
#ifndef HE_RECAL_MAX_SPREAD
#    define HE_RECAL_MAX_SPREAD NOISE_CEILING_THRESHOLD
#endif

he_half_t he_this_half(void) {
    return is_keyboard_left() ? HE_HALF_LEFT : HE_HALF_RIGHT;
}

static void rescale_all(void) {
    for (uint8_t i = 0; i < 4; i++) he_rescale_values(i);
}

static inline uint16_t rs(uint16_t v, uint8_t row, uint8_t col) {
    return rescale(v, 0, 1023, he_config.noise_ceiling[row][col], he_config.bottoming_reading[row][col]);
}

// ---- runs on whichever half this code is executing on --------------------------------------
bool he_cmd_local(const he_msg_t *m, he_reply_t *r) {
    r->ok = 0; r->value = 0; r->value2 = 0;
    uint8_t row = m->row, col = m->col;
    bool needs_key = ((m->cmd == HE_CMD_SET_FIELD || m->cmd == HE_CMD_GET_FIELD) && m->field != HE_F_MODE) || m->cmd == HE_CMD_GET_CALIB || m->cmd == HE_CMD_APPLY_ALL;
    if (needs_key && (row >= HE_MATRIX_ROWS || col >= MATRIX_COLS)) return false;

    switch (m->cmd) {
        case HE_CMD_SET_FIELD: {
            uint16_t v = m->value;
            switch (m->field) {
                case HE_F_M0_ACT:     he_config.per_key_mode_0_actuation_threshold[row][col] = v; he_config.rescaled_mode_0_actuation_threshold[row][col] = rs(v, row, col); break;
                case HE_F_M0_REL:     he_config.per_key_mode_0_release_threshold[row][col]   = v; he_config.rescaled_mode_0_release_threshold[row][col]   = rs(v, row, col); break;
                case HE_F_M1_DZ:      he_config.per_key_mode_1_initial_deadzone[row][col]    = v; he_config.rescaled_mode_1_initial_deadzone_offset[row][col] = rs(v, row, col); break;
                case HE_F_M1_ACT_OFF: he_config.per_key_mode_1_actuation_offset[row][col]    = (uint8_t)v; break;
                case HE_F_M1_REL_OFF: he_config.per_key_mode_1_release_offset[row][col]      = (uint8_t)v; break;
                case HE_F_BOTTOM_DZ:  he_config.per_key_bottom_deadzone[row][col]            = v; he_config.rescaled_bottom_deadzone[row][col] = rs(v, row, col); break;
                case HE_F_MODE:       he_config.actuation_mode = (uint8_t)v; break;   // persisted by HE_CMD_SAVE
                default: return false;
            }
            break;
        }
        case HE_CMD_GET_FIELD: {
            switch (m->field) {
                case HE_F_M0_ACT:     r->value = he_config.per_key_mode_0_actuation_threshold[row][col]; break;
                case HE_F_M0_REL:     r->value = he_config.per_key_mode_0_release_threshold[row][col];   break;
                case HE_F_M1_DZ:      r->value = he_config.per_key_mode_1_initial_deadzone[row][col];    break;
                case HE_F_M1_ACT_OFF: r->value = he_config.per_key_mode_1_actuation_offset[row][col];    break;
                case HE_F_M1_REL_OFF: r->value = he_config.per_key_mode_1_release_offset[row][col];      break;
                case HE_F_BOTTOM_DZ:  r->value = he_config.per_key_bottom_deadzone[row][col];            break;
                case HE_F_MODE:       r->value = he_config.actuation_mode; break;
                default: return false;
            }
            break;
        }
        case HE_CMD_GET_CALIB:
            r->value  = he_config.noise_ceiling[row][col];
            r->value2 = he_config.bottoming_reading[row][col];
            break;
        case HE_CMD_APPLY_ALL:      // loops over every key and prints: deferred to the main loop
            apply_row = row; apply_col = col;
            pending |= P_APPLY_ALL;
            break;
        case HE_CMD_LIVE_STREAM:
            he_live_stream_enabled = (m->value != 0);
            break;
        case HE_CMD_SAVE:
            pending |= P_SAVE;
            break;
        case HE_CMD_NOISE_RECAL:
            recal_status = 0;
            pending |= P_RECAL;
            break;
        case HE_CMD_CLEAR_BOTTOMING:
            pending |= P_CLEAR_BOTTOM;
            break;
        case HE_CMD_GET_RECAL_STATUS:
            r->value = recal_status;
            break;
        case HE_CMD_BOTTOMING:
            if (m->value == 1) {
                // fresh capture: restart the "lowest reading seen" tracking for every key
                for (uint8_t rr = 0; rr < HE_MATRIX_ROWS; rr++)
                    for (uint8_t cc = 0; cc < MATRIX_COLS; cc++) he_config.bottoming_calibration_starter[rr][cc] = true;
                he_config.bottoming_calibration = true;
            } else {
                pending |= P_BOTTOM_STOP;
            }
            break;
        default:
            return false;
    }
    r->ok = 1;
    return true;
}

// ---- slave side of the RPC ----------------------------------------------------------------
static void he_rpc_handler(uint8_t in_len, const void *in, uint8_t out_len, void *out) {
    he_reply_t r = {0};
    if (in_len >= sizeof(he_msg_t)) {
        he_msg_t m;
        memcpy(&m, in, sizeof m);
        he_cmd_local(&m, &r);
    }
    if (out_len >= sizeof r) memcpy(out, &r, sizeof r);
}

void he_split_init(void) {
    transaction_register_rpc(HE_SYNC_CMD, he_rpc_handler);
}

// ---- master side --------------------------------------------------------------------------
bool he_cmd_half(he_half_t half, const he_msg_t *m, he_reply_t *r) {
    if (half == he_this_half()) return he_cmd_local(m, r);
    if (!is_keyboard_master()) return false;      // only the master drives the other half
    for (uint8_t attempt = 0; attempt < 3; attempt++) {
        if (transaction_rpc_exec(HE_SYNC_CMD, sizeof(he_msg_t), m, sizeof(he_reply_t), r)) return r->ok;
    }
    return false;
}

bool he_cmd_both(const he_msg_t *m) {
    he_reply_t r;
    bool ok_local = he_cmd_local(m, &r);
    he_half_t other = (he_this_half() == HE_HALF_LEFT) ? HE_HALF_RIGHT : HE_HALF_LEFT;
    bool ok_other = he_cmd_half(other, m, &r);
    return ok_local && ok_other;
}

// ---- calibration helpers -------------------------------------------------------------------
// Same derivation keyboard_post_init_kb() used to do inline. Keys whose bottoming was never calibrated
// (EEPROM value 0) get "idle - 150 counts" as an assumed bottom, so a new idle baseline moves it too.
void he_apply_calibration(void) {
    for (uint8_t row = 0; row < HE_MATRIX_ROWS; row++) {
        for (uint8_t col = 0; col < MATRIX_COLS; col++) {
            he_config.extremum[row][col] = DEFAULT_EXTREMUM;
            if (eeprom_he_config.bottoming_reading[row][col] == 0) {
                uint16_t n = he_config.noise_ceiling[row][col];
                he_config.bottoming_reading[row][col] = (n > 150) ? (n - 150) : 0;
            } else {
                he_config.bottoming_reading[row][col] = eeprom_he_config.bottoming_reading[row][col];
            }
        }
    }
    rescale_all();
}

// Measure the idle baseline like he_noise_ceiling(), but also track the spread of each key's samples.
// Commits only if every key was steady; otherwise leaves the current calibration untouched.
static bool recal_measure(void) {
    static uint16_t sum[HE_MATRIX_ROWS][MATRIX_COLS], lo[HE_MATRIX_ROWS][MATRIX_COLS], hi[HE_MATRIX_ROWS][MATRIX_COLS];
    if (he_config.bottoming_calibration) return false;   // mid bottoming-calibration: don't touch anything
    for (uint8_t row = 0; row < HE_MATRIX_ROWS; row++)
        for (uint8_t col = 0; col < MATRIX_COLS; col++) { sum[row][col] = 0; lo[row][col] = 0xFFFF; hi[row][col] = 0; }

    for (uint8_t i = 0; i < DEFAULT_NOISE_CEILING_SAMPLING_COUNT; i++) {
        for (uint8_t col = 0; col < MATRIX_COLS; col++) {
            select_amux(col);
            for (uint8_t row = 0; row < HE_MATRIX_ROWS; row++) {
                if (!he_key_present(row, col)) continue;
                uint16_t v = he_readkey_raw(row);
                sum[row][col] += v;
                if (v < lo[row][col]) lo[row][col] = v;
                if (v > hi[row][col]) hi[row][col] = v;
            }
        }
        wait_ms(5);
    }
    for (uint8_t row = 0; row < HE_MATRIX_ROWS; row++)
        for (uint8_t col = 0; col < MATRIX_COLS; col++)
            if (he_key_present(row, col) && (hi[row][col] - lo[row][col]) > HE_RECAL_MAX_SPREAD) {
                uprintf("HE recal: key [%u,%u] not steady (spread %u)\n", row, col, hi[row][col] - lo[row][col]);
                return false;
            }
    for (uint8_t row = 0; row < HE_MATRIX_ROWS; row++)
        for (uint8_t col = 0; col < MATRIX_COLS; col++)
            he_config.noise_ceiling[row][col] = he_key_present(row, col) ? (sum[row][col] / DEFAULT_NOISE_CEILING_SAMPLING_COUNT) : 0;
    return true;
}

// ---- master-side recalibration sequencer ---------------------------------------------------
#define RECAL_SETTLE_MS       500   // wait after the keycode is released so the finger is off
#define RECAL_RETRY_MS        300
#define RECAL_MEASURE_WAIT_MS 450   // 30 samples x 5 ms = 150 ms + housekeeping latency
#define RECAL_MAX_TRIES       20    // about 6 s of retrying, then give up
enum { RC_IDLE, RC_SETTLE, RC_MEASURING };
static uint8_t  rc_state = RC_IDLE;
static uint8_t  rc_tries = 0;
static uint32_t rc_deadline = 0;

void he_recal_request(void) {
    rc_state    = RC_SETTLE;
    rc_tries    = 0;
    rc_deadline = timer_read32() + RECAL_SETTLE_MS;
}

static bool any_key_down(void) {
    for (uint8_t r = 0; r < MATRIX_ROWS; r++) {
        matrix_row_t row = matrix_get_row(r);
        if (r == 0 || r == HE_MATRIX_ROWS) row &= ~((matrix_row_t)1 << 3);   // encoder push slots
        if (row) return true;
    }
    return false;
}

static void rc_retry(void) {
    if (++rc_tries > RECAL_MAX_TRIES) {
        uprintf("HE recal: gave up (key held or readings not steady)\n");
        rc_state = RC_IDLE;
        return;
    }
    rc_state    = RC_SETTLE;
    rc_deadline = timer_read32() + RECAL_RETRY_MS;
}

static void recal_task(void) {
    if (rc_state == RC_IDLE || !is_keyboard_master()) return;
    if (!timer_expired32(timer_read32(), rc_deadline)) return;

    bool      linked = is_transport_connected();
    he_half_t other  = (he_this_half() == HE_HALF_LEFT) ? HE_HALF_RIGHT : HE_HALF_LEFT;
    he_reply_t r;

    if (rc_state == RC_SETTLE) {
        if (any_key_down()) { rc_retry(); return; }
        he_msg_t m = { .cmd = HE_CMD_NOISE_RECAL };
        he_cmd_local(&m, &r);                       // this half: flag set, runs below in this same task
        if (linked && !he_cmd_half(other, &m, &r)) { rc_retry(); return; }
        rc_state    = RC_MEASURING;
        rc_deadline = timer_read32() + RECAL_MEASURE_WAIT_MS;
        return;
    }

    // RC_MEASURING: ask both halves how it went
    he_msg_t m = { .cmd = HE_CMD_GET_RECAL_STATUS };
    uint8_t  s_local = 0, s_other = 1;
    if (he_cmd_local(&m, &r)) s_local = (uint8_t)r.value;
    if (linked) { s_other = he_cmd_half(other, &m, &r) ? (uint8_t)r.value : 0; }
    if (s_local == 0 || s_other == 0) {             // still running (or no answer yet): look again shortly
        if (++rc_tries > RECAL_MAX_TRIES) { uprintf("HE recal: gave up waiting\n"); rc_state = RC_IDLE; }
        else rc_deadline = timer_read32() + 100;
        return;
    }
    if (s_local == 1 && s_other == 1) {
        uprintf("HE recal: done%s\n", linked ? " (both halves)" : " (this half only, other half not linked)");
        rc_state = RC_IDLE;
    } else {
        rc_retry();                                  // a half saw movement: wait and measure again
    }
}

// ---- deferred work (flash writes, ADC sampling): main loop only ---------------------------
static void do_bottom_stop(void) {
    he_config.bottoming_calibration = false;
    for (uint8_t row = 0; row < HE_MATRIX_ROWS; row++) {
        for (uint8_t col = 0; col < MATRIX_COLS; col++) {
            if (!he_key_present(row, col)) continue;
            if ((he_config.noise_ceiling[row][col] - BOTTOMING_CALIBRATION_THRESHOLD) < he_config.bottoming_reading[row][col]) {
                eeprom_he_config.bottoming_reading[row][col] = 0;    // key not pressed far enough: treat as uncalibrated
            } else {
                eeprom_he_config.bottoming_reading[row][col] = he_config.bottoming_reading[row][col];
            }
        }
    }
    rescale_all();
    eeconfig_update_kb_datablock(&eeprom_he_config, 0, EECONFIG_KB_DATA_SIZE);
}

static void do_clear_bottoming(void) {
    for (uint8_t row = 0; row < HE_MATRIX_ROWS; row++)
        for (uint8_t col = 0; col < MATRIX_COLS; col++) eeprom_he_config.bottoming_reading[row][col] = 0;
    eeconfig_update_kb_datablock(&eeprom_he_config, 0, EECONFIG_KB_DATA_SIZE);
    he_apply_calibration();
}

static void do_save(void) {
    eeprom_he_config.actuation_mode = he_config.actuation_mode;
    for (uint8_t row = 0; row < HE_MATRIX_ROWS; row++) {
        for (uint8_t col = 0; col < MATRIX_COLS; col++) {
            eeprom_he_config.per_key_mode_0_actuation_threshold[row][col] = he_config.per_key_mode_0_actuation_threshold[row][col];
            eeprom_he_config.per_key_mode_0_release_threshold[row][col]   = he_config.per_key_mode_0_release_threshold[row][col];
            eeprom_he_config.per_key_mode_1_initial_deadzone[row][col]    = he_config.per_key_mode_1_initial_deadzone[row][col];
            eeprom_he_config.per_key_mode_1_actuation_offset[row][col]    = he_config.per_key_mode_1_actuation_offset[row][col];
            eeprom_he_config.per_key_mode_1_release_offset[row][col]      = he_config.per_key_mode_1_release_offset[row][col];
            eeprom_he_config.per_key_bottom_deadzone[row][col]            = he_config.per_key_bottom_deadzone[row][col];
        }
    }
    eeconfig_update_kb_datablock(&eeprom_he_config, 0, EECONFIG_KB_DATA_SIZE);
    rescale_all();
}

#ifdef HE_SPLIT_SELFTEST
// Bring-up check: once the halves are linked, ask both halves for the calibration of their first key and print it.
static void selftest(void) {
    static bool     done = false;
    static uint32_t connected_since = 0;
    if (!is_keyboard_master()) return;
    if (!is_transport_connected()) { done = false; connected_since = 0; return; }
    if (!connected_since) connected_since = timer_read32();
    if (done || timer_elapsed32(connected_since) < 3000) return;
    done = true;
    he_msg_t m = { .cmd = HE_CMD_GET_CALIB, .row = 0, .col = 0 };
    he_reply_t rl, rr;
    bool okl = he_cmd_half(HE_HALF_LEFT,  &m, &rl);
    bool okr = he_cmd_half(HE_HALF_RIGHT, &m, &rr);
    uprintf("HE sync selftest: left %s noise=%u bottom=%u | right %s noise=%u bottom=%u\n",
            okl ? "ok" : "FAIL", rl.value, rl.value2, okr ? "ok" : "FAIL", rr.value, rr.value2);
}
#endif

void he_split_task(void) {
    recal_task();
    uint8_t p;
    ATOMIC_BLOCK_FORCEON {           // read-and-clear without losing a flag set by the RPC handler in between
        p = pending;
        pending = 0;
    }
    if (p) {
        if (p & P_APPLY_ALL) he_apply_key_to_all(apply_row, apply_col);
        if (p & P_CLEAR_BOTTOM) do_clear_bottoming();
        if (p & P_BOTTOM_STOP) do_bottom_stop();
        if (p & P_RECAL) {
            if (recal_measure()) { he_apply_calibration(); recal_status = 1; }
            else                 { recal_status = 2; }
        }
        if (p & P_SAVE) do_save();
    }
#ifdef HE_SPLIT_SELFTEST
    selftest();
#endif
}