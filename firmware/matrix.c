/* Copyright 2023 Cipulot, 2024 byungyoonc
 * GPL-2.0-or-later, see the original silakka54_he/matrix.c
 *
 * qrHE76 changes: the encoder push button (GP2, active-low to GND) is read
 * here and reported as a normal matrix key in an otherwise empty slot:
 *   left  half: matrix [0,3]   right half: matrix [3,3] (= row 0 of the slave, shifted by 3)
 * Both slots have no Hall sensor (masked in HE_PRESENT_*), so he_matrix_scan() never touches them.
 */

#include "he_switch_matrix.h"
#include "matrix.h"
#include "timer.h"
#include "gpio.h"

#define ENC_PUSH_PIN GP2
#define ENC_PUSH_ROW 0
#define ENC_PUSH_COL 3

static uint16_t last_stream_time = 0;

void matrix_init_custom(void) {
    // Initialize HE
    he_init();

    gpio_set_pin_input_high(ENC_PUSH_PIN);

    // Get the noise ceiling at boot
    he_noise_ceiling();
}

bool matrix_scan_custom(matrix_row_t current_matrix[]) {
    bool matrix_has_changed = he_matrix_scan(current_matrix);

    // Encoder push: pressed = pin pulled low
    matrix_row_t old_row = current_matrix[ENC_PUSH_ROW];
    if (gpio_read_pin(ENC_PUSH_PIN)) {
        current_matrix[ENC_PUSH_ROW] &= ~((matrix_row_t)1 << ENC_PUSH_COL);
    } else {
        current_matrix[ENC_PUSH_ROW] |= ((matrix_row_t)1 << ENC_PUSH_COL);
    }
    matrix_has_changed |= (old_row != current_matrix[ENC_PUSH_ROW]);

    if (he_live_stream_enabled && timer_elapsed(last_stream_time) > 200) {
        he_print_matrix();
        last_stream_time = timer_read();
    }

    return matrix_has_changed;
}