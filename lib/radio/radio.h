// radio.h - LoRa set-up shared by TX and RX (Arduino only).
//
// All radio settings come from config.h, so both units are guaranteed to
// use the same frequency, SF, bandwidth, coding rate and sync word.

#pragma once

// Initialise the SX127x. Returns false if the module does not answer.
bool radio_begin();
