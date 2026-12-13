// config.h - every tunable setting for BOTH units lives here.
//
// Rule: logic files never contain magic numbers. To change a threshold,
// a timing or a radio setting, edit this file only.
//
// Anything marked PLACEHOLDER is NOT a measured or calibrated value.
// It only makes the code compile and run on the bench. Replace it with
// values from calibration (see analysis/compensation_fit.py) before
// drawing any conclusions from the results.
//
// The analysis scripts in analysis/ read the numeric #defines from this
// file, so the PC replay uses exactly the same parameters as the firmware.

#pragma once

#include <stdint.h>

// ===================================================================
// LoRa radio (shared by TX and RX - both sides MUST match)
// ===================================================================

// Carrier frequency in Hz.
//
// NOT SET ON PURPOSE. The legal frequency band for this device has not
// been confirmed yet. Do not transmit until it is. When it is known:
//   1. Check it matches the band your SX127x module is built for
//      (433 MHz modules cannot be used at 868/915 MHz and vice versa).
//   2. Uncomment the line below and put in the confirmed value.
//
// #define LORA_FREQUENCY_HZ 433000000L   // EXAMPLE ONLY - not confirmed legal

// The firmware refuses to compile until the frequency is set.
// (Unit tests on the PC do not use the radio, so they skip this check.)
#if !defined(UNIT_TEST) && !defined(LORA_FREQUENCY_HZ)
#error "LORA_FREQUENCY_HZ is not set. Confirm the legal frequency, then set it in lib/common/config.h."
#endif

#define LORA_SPREADING_FACTOR   7        // SF7
#define LORA_BANDWIDTH_HZ       125000L  // 125 kHz
#define LORA_CODING_RATE_DENOM  5        // coding rate 4/5
#define LORA_SYNC_WORD          0x12     // private network (0x34 is reserved for LoRaWAN)

// Transmit power in dBm. Kept at the minimum the library allows on the
// PA_BOOST pin (2 dBm). Only raise it if the bench/field test shows the
// link fails, and then only as far as needed.
#define LORA_TX_POWER_DBM       2

// LoRa SPI control pins (MOSI D11, MISO D12, SCK D13 are the hardware SPI pins).
#define PIN_LORA_NSS    10
#define PIN_LORA_RESET  9
#define PIN_LORA_DIO0   2

// ===================================================================
// Packet
// ===================================================================

// Node ID of the transmitter. The receiver only accepts this ID.
#define NODE_ID 1

// ===================================================================
// Transmitter: sensors and timing
// ===================================================================

#define PIN_MQ135       A1     // MQ-135 analog output (used by firmware only)
#define BME280_ADDR_1   0x76   // tried first
#define BME280_ADDR_2   0x77   // tried if the first fails

#define SAMPLES_PER_CYCLE   5      // median of this many samples each cycle
#define SAMPLE_GAP_MS       20     // pause between the samples in a cycle
#define CYCLE_PERIOD_MS     2000   // PLACEHOLDER: one reading every 2 s

#define TX_PERIOD_MS        10000  // routine packet every 10 s
#define TX_MIN_GAP_MS       5000   // never send two packets closer than 5 s

// MQ-135 warm-up time in seconds. While it runs, the WARMUP flag is set
// and the air-quality rule is not evaluated.
// PLACEHOLDER: 300 s is for bench testing only. For the very first use of
// a new sensor the datasheet preheat is 24 h or more (86400 s).
#define MQ135_WARMUP_S      300UL

// MQ-135 fault: ADC median stuck at 0 or 1023 for this many cycles in a row.
#define MQ135_ADC_MIN       0
#define MQ135_ADC_MAX       1023
#define MQ135_STUCK_CYCLES  3

// BME280 readings outside these limits are treated as invalid (fault).
// These are the sensor's datasheet operating limits, not calibration values.
#define BME_T_MIN_C         -40.0f
#define BME_T_MAX_C          85.0f
#define BME_RH_MIN_PCT        0.0f
#define BME_RH_MAX_PCT      100.0f

// ===================================================================
// Compensation:  R = A135 - B(T, RH),   B = b0 + b1*T + b2*RH
// ===================================================================
// PLACEHOLDERS until fitted with analysis/compensation_fit.py.
// b1 = b2 = 0 means "constant baseline", i.e. no temperature/humidity
// compensation. With b0 = 0, R is simply the filtered ADC value.
#define COMP_B0   0.0f   // PLACEHOLDER (ADC counts)
#define COMP_B1   0.0f   // PLACEHOLDER (ADC counts per degC)
#define COMP_B2   0.0f   // PLACEHOLDER (ADC counts per %RH)

// ===================================================================
// Air-quality rule
// ===================================================================
// ABNORMAL when R > AQ_T135 for AQ_N_ON readings in a row.
// Back to NORMAL only after AQ_M_OFF readings in a row below
// (AQ_T135 - AQ_HYSTERESIS).
#define AQ_T135          512.0f  // PLACEHOLDER (mid-scale, not calibrated)
#define AQ_HYSTERESIS     20.0f  // PLACEHOLDER
#define AQ_N_ON           3
#define AQ_M_OFF          3

// Single-threshold baseline used ONLY by analysis/replay.py for comparison
// (raw ADC, no filter, no compensation).
#define BASELINE_RAW_THRESHOLD 512.0f  // PLACEHOLDER

// ===================================================================
// Receiver
// ===================================================================

#define RX_TIMEOUT_MS       30000UL  // T_OUT: no valid packet this long -> COMM_FAULT

#define PIN_BUZZER          3        // active buzzer via transistor
#define PIN_LED_AIR         6        // air-quality LED
#define PIN_LED_FAULT       7        // communication-fault LED

#define USE_OLED            1        // set to 0 if no SSD1306 is fitted
#define OLED_I2C_ADDR       0x3C
#define OLED_WIDTH          128
#define OLED_HEIGHT         64
#define OLED_REFRESH_MS     1000
#define SERIAL_STATUS_MS    5000     // "# NO DATA" status line period on Serial

// Output patterns (all non-blocking, timed with millis()).
#define BEEP_ON_MS          100      // abnormal: one short beep...
#define BEEP_PERIOD_MS      5000     // ...repeated every 5 s
#define SLOW_BLINK_MS       1000     // sensor fault / warm-up: LED toggles every 1 s
#define FAULT_FLASH_MS      250      // comm fault: fault LED toggles every 250 ms
#define ALT_TONE_ON_MS      400      // comm fault tone: 400 ms on...
#define ALT_TONE_OFF_MS     200      // ...200 ms off, 400 ms on, then...
#define ALT_TONE_PAUSE_MS   2000     // ...a 2 s pause (repeats)
