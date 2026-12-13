#include "aq_logic.h"
#include "config.h"

// ---------------- Compensation ----------------

float aq_compensate(float a135, float temp_c, float rh_pct, bool bme_ok,
                    const CompCoeffs *c)
{
    float baseline = c->b0;                               // constant part
    if (bme_ok) {
        baseline += c->b1 * temp_c + c->b2 * rh_pct;      // add T/RH terms only with good data
    }
    return a135 - baseline;
}

// ---------------- Air-quality rule ----------------

void aq_rule_init(AqRule *r)
{
    r->abnormal    = false;
    r->above_count = 0;
    r->below_count = 0;
}

bool aq_rule_update(AqRule *r, const AqParams *p, float value)
{
    if (!r->abnormal) {
        // NORMAL: count readings above the threshold; any reading at or
        // below it restarts the count.
        if (value > p->t135) {
            r->above_count++;
        } else {
            r->above_count = 0;
        }
        if (r->above_count >= p->n_on) {
            r->abnormal    = true;
            r->above_count = 0;
            r->below_count = 0;
            return true;                       // NORMAL -> ABNORMAL
        }
    } else {
        // ABNORMAL: count readings below the lower (hysteresis) level.
        if (value < p->t135 - p->hysteresis) {
            r->below_count++;
        } else {
            r->below_count = 0;
        }
        if (r->below_count >= p->m_off) {
            r->abnormal    = false;
            r->above_count = 0;
            r->below_count = 0;
            return true;                       // ABNORMAL -> NORMAL
        }
    }
    return false;
}

// ---------------- MQ-135 stuck detector ----------------

void stuck_init(StuckDetector *s)
{
    s->count = 0;
    s->fault = false;
}

bool stuck_update(StuckDetector *s, uint16_t adc, uint16_t lo, uint16_t hi,
                  uint8_t limit)
{
    if (adc == lo || adc == hi) {
        if (s->count < 255) s->count++;        // avoid overflow
    } else {
        s->count = 0;
    }
    s->fault = (s->count >= limit);
    return s->fault;
}

// ---------------- BME280 sanity check ----------------

bool bme_values_valid(float temp_c, float rh_pct)
{
    // NaN is the only value that is not equal to itself.
    if (temp_c != temp_c || rh_pct != rh_pct) return false;
    if (temp_c < BME_T_MIN_C || temp_c > BME_T_MAX_C) return false;
    if (rh_pct < BME_RH_MIN_PCT || rh_pct > BME_RH_MAX_PCT) return false;
    return true;
}
