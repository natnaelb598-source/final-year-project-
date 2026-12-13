// rx_logic.h - receiver decision logic, free of Arduino code so it can be
// unit-tested on the PC:
//   * link state machine INIT -> ACTIVE <-> COMM_FAULT, with timeout
//   * lost-packet counting from sequence-number gaps
//   * choice of output mode from link state + packet flags
//   * LED / buzzer on-off pattern for each mode (pure function of time)

#pragma once

#include <stdint.h>

// ---------------- Link state machine ----------------

enum LinkState {
    LINK_INIT,         // since power-up, no valid packet yet
    LINK_ACTIVE,       // valid packets arriving
    LINK_COMM_FAULT    // no valid packet for longer than the timeout
};

struct RxLink {
    LinkState state;
    uint32_t  last_rx_ms;   // time of last valid packet (or of start-up)
    bool      have_seq;     // true once at least one packet has arrived
    uint16_t  last_seq;
    uint32_t  received;     // valid packets received
    uint32_t  lost;         // packets missing, from sequence gaps
};

void rx_link_init(RxLink *l, uint32_t now_ms);

// Call for every valid packet. Returns how many packets were lost in the
// gap before this one (0 if none, or if the transmitter restarted).
uint16_t rx_link_on_packet(RxLink *l, uint16_t seq, uint32_t now_ms);

// Call often. Moves to COMM_FAULT if no valid packet for timeout_ms
// (counted from start-up if nothing was ever received).
// Returns true if the state changed.
bool rx_link_tick(RxLink *l, uint32_t now_ms, uint32_t timeout_ms);

// Milliseconds since the last valid packet (or since start-up).
uint32_t rx_link_age_ms(const RxLink *l, uint32_t now_ms);

// ---------------- Outputs ----------------

enum OutMode {
    OUT_WAITING,       // INIT: nothing received yet
    OUT_NORMAL,        // fresh data, air quality normal
    OUT_ABNORMAL,      // air quality abnormal
    OUT_SENSOR_WARN,   // sensor fault or warm-up (and not abnormal)
    OUT_COMM_FAULT     // link lost
};

// Priority: COMM_FAULT > ABNORMAL > SENSOR_WARN > NORMAL.
// An abnormal flag always wins over a sensor fault, so a fault can
// never hide an active alert.
OutMode rx_select_mode(LinkState state, uint8_t flags);

struct Outputs {
    bool air_led;
    bool fault_led;
    bool buzzer;
};

// What the LEDs and buzzer should be doing `ms_in_mode` milliseconds
// after entering `mode`. Called every loop; no delay() needed.
Outputs rx_outputs(OutMode mode, uint32_t ms_in_mode);
