#include QMK_KEYBOARD_H
#include "he_split.h"

// Layer numbers match your ZMK keymap: &to 1 / &mo 2
enum layers { _BASE = 0, _MOUSE = 1, _FN = 2 };

// LAYOUT() argument order = visual order, top-left to bottom-right (see layout_reference.txt):
//   F row (12, plus the two encoder pushes at each end = 14) | number row (14) | QWERTY row (14) | home row (13) | shift row (13) | bottom row (10)
const uint16_t PROGMEM keymaps[][MATRIX_ROWS][MATRIX_COLS] = {
    [_BASE] = LAYOUT(
        KC_MUTE, KC_F1,   KC_F2,   KC_F3,   KC_F4,   KC_F5,                 KC_F6,   KC_F7,   KC_F8,   KC_F9,   KC_F10,  KC_F11,  KC_F12,  KC_MPLY,
        KC_ESC, KC_1,    KC_2,    KC_3,    KC_4,    KC_5,                   KC_6,    KC_7,    KC_8,    KC_9,    KC_0,    KC_MINS, KC_EQL,  KC_BSPC,
        KC_TAB, KC_Q,    KC_W,    KC_E,    KC_R,    KC_T,                   KC_Y,    KC_U,    KC_I,    KC_O,    KC_P,    KC_LBRC, KC_RBRC, KC_BSLS,
        MO(_FN),KC_A,    KC_S,    KC_D,    KC_F,    KC_G,                   KC_H,    KC_J,    KC_K,    KC_L,    KC_SCLN, KC_QUOT, KC_ENT,
        KC_LSFT,KC_Z,    KC_X,    KC_C,    KC_V,    KC_B,                   KC_N,    KC_M,    KC_COMM, KC_DOT,  KC_SLSH, KC_UP,   KC_DEL,
        KC_LCTL,KC_LWIN, KC_LALT, KC_SPC,                                   KC_SPC,  TO(_MOUSE), MO(_FN), KC_LEFT, KC_DOWN, KC_RGHT
    ),

    // Placeholder mouse layer (TO(_MOUSE) is sticky, so the same key returns to base)
    [_MOUSE] = LAYOUT(
        KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS,                KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS,
        KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS,                KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS,
        KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS,                KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS,
        KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS,                KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS,
        KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS,                KC_TRNS, KC_TRNS, MS_WHLU, MS_WHLD,MS_BTN3, KC_MS_U, MS_BTN2,
        KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS,                                  KC_TRNS, TO(_BASE), MS_BTN1, KC_MS_L, KC_MS_D, KC_MS_R
    ),

    // Fn layer, from the secondary legends printed on your layout picture
    [_FN] = LAYOUT(
        KC_TRNS, RM_TOGG, RM_NEXT, RM_PREV, RM_HUEU, RM_HUED,                RM_SATU, RM_SATD, RM_VALU, RM_VALD, RM_SPDU, RM_SPDD, KC_TRNS,  KC_TRNS,
        KC_GRV,KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS,                  KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS,
        KC_TRNS,HE_RECAL, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS,                KC_P7,    KC_P8,    KC_P9,    KC_PAST, KC_TRNS, KC_TRNS, KC_TRNS, KC_INS,
        KC_TRNS,KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS,                 KC_P4,    KC_P5,    KC_P6,    KC_PMNS, KC_TRNS, KC_TRNS, KC_TRNS,
        KC_TRNS,KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS, KC_TRNS,                 KC_P1,    KC_P2,    KC_P3,    KC_PPLS,  KC_TRNS, KC_TRNS, KC_TRNS,
        KC_TRNS,KC_TRNS, KC_TRNS, KC_TRNS,                                   KC_P0, KC_TRNS,  MO(_FN), KC_TRNS, KC_TRNS, KC_TRNS
    ),
};

// Encoder rotation. Indices: 0 = left half, 1 = right half. ENCODER_CCW_CW(counter-clockwise, clockwise).
// Push buttons are ordinary matrix keys (first/last entry of the F row above).
#ifdef ENCODER_MAP_ENABLE
const uint16_t PROGMEM encoder_map[][NUM_ENCODERS][NUM_DIRECTIONS] = {
    [_BASE]  = { ENCODER_CCW_CW(KC_WH_D, KC_WH_U), ENCODER_CCW_CW(KC_VOLD, KC_VOLU) },
    [_MOUSE] = { ENCODER_CCW_CW(KC_TRNS, KC_TRNS), ENCODER_CCW_CW(KC_TRNS, KC_TRNS) },
    [_FN]    = { ENCODER_CCW_CW(KC_PGDN, KC_PGUP), ENCODER_CCW_CW(KC_MPRV, KC_MNXT) },
};
#endif