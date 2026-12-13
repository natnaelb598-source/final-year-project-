#include "rx_logic.h"
#include "config.h"
#include "packet.h"

// ---------------- Link state machine ----------------

void rx_link_init(RxLink *l, uint32_t now_ms)
{
    l->state      = LINK_INIT;
    l->last_rx_ms = now_ms;     // timeout is counted from start-up at first
    l->have_seq   = false;
    l->last_seq   = 0;
    l->received   = 0;
    l->lost       = 0;
}

uint16_t rx_link_on_packet(RxLink *l, uint16_t seq, uint32_t now_ms)
{
    uint16_t gap_lost = 0;

    if (l->have_seq) {
        // Unsigned 16-bit subtraction handles the 65535 -> 0 wrap-around.
        uint16_t diff = (uint16_t)(seq - l->last_seq);
        // diff == 1 is the normal case. A "backwards" jump (diff >= 0x8000)
        // means the transmitter restarted and its counter began again
        // from 0: that is not counted as loss.
        if (diff >= 1 && diff < 0x8000) {
            gap_lost = (uint16_t)(diff - 1);
        }
    }

    l->have_seq   = true;
    l->last_seq   = seq;
    l->received++;
    l->lost      += gap_lost;
    l->last_rx_ms = now_ms;     // a valid packet resets the timeout
    l->state      = LINK_ACTIVE;  // from INIT or COMM_FAULT back to ACTIVE
    return gap_lost;
}

bool rx_link_tick(RxLink *l, uint32_t now_ms, uint32_t timeout_ms)
{
    if (l->state != LINK_COMM_FAULT && rx_link_age_ms(l, now_ms) >= timeout_ms) {
        l->state = LINK_COMM_FAULT;
        return true;
    }
    return false;
}

uint32_t rx_link_age_ms(const RxLink *l, uint32_t now_ms)
{
    // Unsigned subtraction stays correct when millis() wraps (~49 days).
    return now_ms - l->last_rx_ms;
}

// ---------------- Outputs ----------------

OutMode rx_select_mode(LinkState state, uint8_t flags)
{
    if (state == LINK_INIT)       return OUT_WAITING;
    if (state == LINK_COMM_FAULT) return OUT_COMM_FAULT;
    if (flags & PKT_FLAG_AQ_ABNORMAL) return OUT_ABNORMAL;
    if (flags & (PKT_FLAG_MQ_FAULT | PKT_FLAG_BME_FAULT | PKT_FLAG_WARMUP)) {
        return OUT_SENSOR_WARN;
    }
    return OUT_NORMAL;
}

Outputs rx_outputs(OutMode mode, uint32_t t)
{
    Outputs o = {false, false, false};   // default: everything off

    switch (mode) {
    case OUT_ABNORMAL:
        o.air_led = true;                                  // steady
        o.buzzer  = (t % BEEP_PERIOD_MS) < BEEP_ON_MS;     // short beep, slowly repeated
        break;

    case OUT_SENSOR_WARN:
        o.air_led = ((t / SLOW_BLINK_MS) % 2) == 0;        // slow blink, silent
        break;

    case OUT_COMM_FAULT: {
        o.fault_led = ((t / FAULT_FLASH_MS) % 2) == 0;     // fast flash
        // Alternating tone: on - off - on - long pause, then repeat.
        const uint32_t cycle = 2 * ALT_TONE_ON_MS + ALT_TONE_OFF_MS + ALT_TONE_PAUSE_MS;
        uint32_t p = t % cycle;
        o.buzzer = (p < ALT_TONE_ON_MS) ||
                   (p >= ALT_TONE_ON_MS + ALT_TONE_OFF_MS &&
                    p <  2 * ALT_TONE_ON_MS + ALT_TONE_OFF_MS);
        break;
    }

    case OUT_WAITING:
    case OUT_NORMAL:
    default:
        break;                                             // all off
    }
    return o;
}
