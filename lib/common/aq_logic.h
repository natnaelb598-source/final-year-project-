// aq_logic.h - transmitter decision logic, kept free of Arduino code so it
// can be unit-tested on the PC:
//   * compensation      R = A135 - B(T, RH)
//   * air-quality rule  N-in-a-row to alarm, M-in-a-row (with hysteresis) to clear
//   * MQ-135 stuck-ADC fault detector
//   * BME280 value sanity check

#pragma once

#include <stdint.h>

// ---------------- Compensation ----------------

// Coefficients of the baseline B = b0 + b1*T + b2*RH.
struct CompCoeffs {
    float b0;
    float b1;
    float b2;
};

// Compensated MQ-135 value R. If the BME280 is not OK, T and RH are
// ignored and the constant baseline b0 is used instead.
float aq_compensate(float a135, float temp_c, float rh_pct, bool bme_ok,
                    const CompCoeffs *c);

// ---------------- Air-quality rule ----------------

struct AqParams {
    float   t135;        // threshold T135
    float   hysteresis;  // clear only below (t135 - hysteresis)
    uint8_t n_on;        // readings in a row above t135 to go ABNORMAL
    uint8_t m_off;       // readings in a row below the clear level to go NORMAL
};

struct AqRule {
    bool    abnormal;      // current state
    uint8_t above_count;   // consecutive readings above t135 (while NORMAL)
    uint8_t below_count;   // consecutive readings below clear level (while ABNORMAL)
};

void aq_rule_init(AqRule *r);

// Feed one reading R. Returns true if the state changed.
bool aq_rule_update(AqRule *r, const AqParams *p, float value);

// ---------------- MQ-135 stuck detector ----------------

struct StuckDetector {
    uint8_t count;   // consecutive stuck readings
    bool    fault;
};

void stuck_init(StuckDetector *s);

// Feed one ADC median. A reading equal to lo or hi counts as "stuck".
// fault becomes true after `limit` stuck readings in a row and clears on
// the first normal reading. Returns the fault state.
bool stuck_update(StuckDetector *s, uint16_t adc, uint16_t lo, uint16_t hi,
                  uint8_t limit);

// ---------------- BME280 sanity check ----------------

// True if T and RH are real numbers inside the sensor's operating limits.
bool bme_values_valid(float temp_c, float rh_pct);
