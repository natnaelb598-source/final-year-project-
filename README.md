# LoRa Air-Quality Monitor (final-year project)

Two Arduino Nanos (ATmega328P, 5 V) linked by point-to-point LoRa (SX127x). No internet, no LoRaWAN.

- **Transmitter (`tx`)**: MQ-135 + BME280. Takes a median of 5 samples, compensates for temperature and humidity, applies the air-quality rule and sends a 12-byte packet.
- **Receiver (`rx`)**: validates packets, drives the buzzer, LEDs and optional OLED, and detects communication loss.
- **Analysis (`analysis/`)**: Python scripts that run on the PC, never on the Nanos.

> **Before the first transmission:**
> 1. Set `LORA_FREQUENCY_HZ` in `lib/common/config.h`. It is deliberately left unset, so the firmware will not compile until it is. Use only a frequency confirmed as legal for this device, inside the band your SX127x module is built for.
> 2. Connect the antennas to **both** modules before powering them. Transmitting without an antenna can damage the radio.
> 3. Keep `LORA_TX_POWER_DBM` at the minimum that gives a reliable link (default 2 dBm).

## Folder layout

```
platformio.ini          tx, rx (Nano) and native (unit test) environments
lib/common/             shared, Arduino-free code (unit-tested on the PC)
  config.h              ALL settings: radio, pins, timings, thresholds, coefficients
  crc8.*                CRC-8, poly 0x07
  packet.*              12-byte packet pack / unpack
  median.*              median filter
  aq_logic.*            compensation, air-quality rule, MQ-135 stuck detector, BME280 check
  rx_logic.*            receiver link state machine, output modes, LED/buzzer patterns
lib/radio/              LoRa set-up shared by tx and rx (Arduino only)
src/tx/main.cpp         transmitter firmware
src/rx/main.cpp         receiver firmware
test/                   PlatformIO native unit tests
analysis/               Python analysis + synthetic data generator
```

## Wiring

### Both units: LoRa module (through the 3.3 V level shifter)

| SX127x | Nano |
|---|---|
| NSS / CS | D10 |
| MOSI | D11 |
| MISO | D12 |
| SCK | D13 |
| DIO0 | D2 |
| RESET | D9 |
| VCC | 3.3 V supply (see note) |
| GND | GND |

Note: the SX127x draws about 120 mA while transmitting. On many Nano clones the 3.3 V pin cannot supply that much, so use a separate 3.3 V regulator.

### Transmitter

| Part | Pin | Nano |
|---|---|---|
| MQ-135 module | AO | A1 |
| MQ-135 module | VCC / GND | 5 V / GND (heater draws ~150 mA) |
| BME280 | SDA | A4 |
| BME280 | SCL | A5 |
| BME280 | VCC / GND | per breakout (use a 5 V-tolerant breakout, or a level shifter) |

The firmware looks for the BME280 at I2C address 0x76 first, then 0x77.

### Receiver

| Part | Nano |
|---|---|
| Active buzzer (via NPN transistor + base resistor) | D3 |
| Air-quality LED (with series resistor) | D6 |
| Fault LED (with series resistor) | D7 |
| SSD1306 OLED SDA / SCL (optional) | A4 / A5 |

No OLED fitted? Set `USE_OLED` to `0` in `config.h`.

## Build, test, upload

The project-local virtual environment holds PlatformIO and the Python packages. Create it once:

```sh
python3 -m venv .venv
.venv/bin/pip install platformio -r analysis/requirements.txt
```

Then, from the project root:

```sh
.venv/bin/pio test -e native              # unit tests on the PC (no board needed)
.venv/bin/pio run -e tx                   # build transmitter
.venv/bin/pio run -e rx                   # build receiver
.venv/bin/pio run -e tx -t upload --upload-port /dev/ttyUSB0
.venv/bin/pio run -e rx -t upload --upload-port /dev/ttyUSB1
.venv/bin/pio device monitor -b 115200 -p /dev/ttyUSB0
```

Older Nano clones use the old bootloader. If the upload fails with `stk500_recv(): programmer is not responding`, change `board = nanoatmega328` to `board = nanoatmega328new` (or the reverse) in `platformio.ini`.

## Settings and placeholders

Every setting lives in `lib/common/config.h`. Values marked **PLACEHOLDER** are not calibrated. Replace them before drawing conclusions from the results:

| Setting | Meaning | How to set it |
|---|---|---|
| `LORA_FREQUENCY_HZ` | carrier frequency | legal frequency, once confirmed |
| `COMP_B0`, `COMP_B1`, `COMP_B2` | baseline `B = b0 + b1*T + b2*RH` | `analysis/compensation_fit.py` on clean-air data |
| `AQ_T135`, `AQ_HYSTERESIS` | rule threshold and clear margin | calibration, then check with `replay.py` |
| `BASELINE_RAW_THRESHOLD` | comparison detector, used only in `replay.py` | calibration |
| `MQ135_WARMUP_S` | warm-up time (300 s for bench tests) | 86400 (24 h) or more on first use of a new sensor |
| `CYCLE_PERIOD_MS` | time between readings (2 s) | choose for the experiment |

The analysis scripts read these values straight from `config.h`, so the PC replay always matches the firmware.

## How it works

### Transmitter, every `CYCLE_PERIOD_MS`
1. Take 5 samples each of MQ-135 ADC, temperature and humidity, and keep the median of each.
2. **Faults.**
   - MQ-135 fault: the median is stuck at 0 or 1023 for 3 cycles in a row.
   - BME280 fault: no I2C ACK, NaN, or values outside the datasheet limits. While faulty, T and RH are not used and the firmware retries `begin()` each cycle.
3. **Compensation:** `R = A135 - (b0 + b1*T + b2*RH)`. Only `b0` is used while the BME280 is faulty.
4. **Rule:**
   - The state becomes ABNORMAL after `R > T135` for N readings in a row.
   - It returns to NORMAL after M readings in a row below `T135 - hysteresis`.
   - The rule is frozen during warm-up and during an MQ-135 fault. A fault therefore never clears an active alert.
5. **Send a packet:**
   - every 10 s;
   - at once when any flag changes, provided 5 s have passed since the last packet;
   - always at least 5 s after the previous packet.
6. Print one CSV row on Serial.

### Packet (12 bytes, big-endian)

| Byte | Field |
|---|---|
| 0 | start byte `0xA5` |
| 1 | node ID |
| 2–3 | sequence number (uint16) |
| 4 | flags: b0 abnormal, b1 MQ-135 fault, b2 BME280 fault, b3 warm-up, b4–b7 reserved (0) |
| 5–6 | MQ-135 filtered ADC (uint16) |
| 7–8 | temperature, 0.1 °C (int16); `0x8000` = invalid |
| 9–10 | humidity, 0.1 %RH (uint16); `0xFFFF` = invalid |
| 11 | CRC-8 (poly 0x07, init 0x00) over bytes 0–10 |

### Receiver
- A packet is accepted only if the length, start byte, CRC-8 and node ID are all correct. Rejected packets are logged as `#` comment lines and do not reset the timeout.
- **States:**
  - INIT: from power-up until the first valid packet.
  - ACTIVE: valid packets arriving.
  - COMM_FAULT: no valid packet for `RX_TIMEOUT_MS` (30 s).
  - The first valid packet returns the receiver to ACTIVE.
- **Outputs.** All timing uses `millis()`; there is no `delay()` in the loop.

| Condition | Air LED | Fault LED | Buzzer | OLED |
|---|---|---|---|---|
| Waiting (INIT) | off | off | silent | WAITING |
| Normal, data fresh | off | off | silent | AIR OK + readings |
| Air quality abnormal | steady | off | 100 ms beep every 5 s | ABNORMAL + readings |
| Sensor fault or warm-up | slow blink (1 s) | off | silent | readings + fault text |
| COMM_FAULT | off | flashing (250 ms) | on-off-on, then pause | NO DATA + age of last packet |

An abnormal flag always takes priority over a sensor fault. In COMM_FAULT, old readings are never shown.

### Serial logs (115200 baud)
Lines starting with `#` are status comments. The analysis scripts skip them.

- TX: `t_ms,adc_raw,adc_med,temp_c,rh_pct,r_comp,abnormal,mq_fault,bme_fault,warmup,seq_sent`
- RX: `rx_ms,seq,flags,abnormal,mq_fault,bme_fault,warmup,mq135_adc,temp_c,rh_pct,rssi,snr,lost_gap,lost_total,received`

## Analysis

```sh
cd analysis
../.venv/bin/python gen_synthetic.py                       # SYNTHETIC test data -> data/synthetic/
../.venv/bin/python replay.py data/synthetic/tx_log.csv data/synthetic/events.csv --grace-s 30
../.venv/bin/python compensation_fit.py data/synthetic/clean_baseline.csv --plot fit.png
../.venv/bin/python link_stats.py data/synthetic/rx_log.csv --tx-log data/synthetic/tx_log.csv
```

- `serial_log.py PORT OUT.csv`: records a Nano's serial output and adds a PC `host_time` column. Capture TX and RX on the same PC this way to get latency in `link_stats.py`.
- `replay.py`: runs (a) a raw single-threshold baseline and (b) the filtered, compensated N/M rule on a TX log. It reports TP/FP/FN/TN, false-positive rate, missed-detection rate, event miss rate, detection delay and false alarms. The events file is `start_s,end_s` in seconds on the TX clock (`t_ms / 1000`).
- `compensation_fit.py`: least-squares fit of `b0, b1, b2` from a clean-air TX log. Prints the baseline standard deviation with and without compensation, and the lines to paste into `config.h`.
- `link_stats.py`: PDR from sequence numbers (handles wrap-around and TX restarts), RSSI/SNR statistics and, if available, latency.

The synthetic data uses invented numbers to exercise the scripts. Do not report results from it.

## Bench-test checklist

Do these in order, with antennas fitted and the frequency set. Record the result of each test.

1. **Unit tests.** Run `pio test -e native`; all tests pass.
2. **BME280 detect.** Flash TX and open the monitor.
   - Expect `# BME280 found at 0x76` (or `0x77`).
   - Breathe on the sensor: `rh_pct` rises.
   - Unplug SDA: within one cycle `bme_fault` goes to 1 and `temp_c` shows `nan`.
   - Plug SDA back in: the sensor recovers.
3. **MQ-135 read.**
   - `adc_raw` and `adc_med` are stable and not at 0 or 1023.
   - Hold an alcohol swab near the sensor: the values rise.
   - Disconnect AO and tie it to GND: after 3 cycles `mq_fault` goes to 1.
4. **Radio init.** Both units print `# LoRa OK`. If one prints `FAILED`, check the wiring, the level shifter and the 3.3 V supply.
5. **Radio loopback.** With TX running, check that RX logs CSV rows with sensible RSSI/SNR (strong signal at 1 m, e.g. above −60 dBm). Also check that `seq` increases by 1 about every 10 s.
6. **Packet round trip.**
   - The RX values (`mq135_adc`, `temp_c`, `rh_pct`, flags) match the TX row with the same `seq_sent`.
   - A packet sent with a wrong `NODE_ID` (change it on TX only) is logged as `# rejected packet: node id`.
7. **Alert path.**
   - Temporarily lower `AQ_T135` (or use the alcohol swab).
   - After N readings, TX shows `abnormal` = 1 and sends at once (respecting the 5 s gap).
   - RX: air LED steady, short beep every 5 s.
   - Remove the source: the alert clears only after M readings below the hysteresis level.
8. **Warm-up / sensor-fault indication.** Right after TX boot (warm-up), the RX air LED blinks slowly and the buzzer is silent.
9. **Comm-loss test.**
   - Switch the TX off.
   - After 30 s, RX enters COMM_FAULT: fault LED flashing, air LED off, alternating tone. The OLED and Serial show `NO DATA` and the age of the last packet.
   - Switch the TX on: the first valid packet returns RX to ACTIVE.
10. **Lost-packet count.** Shield or move the TX briefly. `lost_gap`/`lost_total` on RX increase and match the missing `seq` values.
11. **RX free RAM.** At start-up RX prints `# free RAM: N`. With the OLED fitted it should be a few hundred bytes. If it is very low, or the board resets, set `USE_OLED 0`.
