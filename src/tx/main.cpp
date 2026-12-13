// Transmitter: MQ-135 + BME280 -> filter -> compensate -> rule -> LoRa packet.
//
// Every CYCLE_PERIOD_MS:
//   1. take SAMPLES_PER_CYCLE samples of MQ-135, T and RH, keep the median
//   2. check for sensor faults
//   3. compensate:  R = A135 - B(T, RH)
//   4. update the air-quality rule (not during warm-up or MQ-135 fault)
//   5. decide whether a packet is due (every 10 s, or at once when the
//      flags change, but never closer than 5 s to the previous packet)
//   6. print one CSV row on Serial
//   7. send the packet if it is due

#include <Arduino.h>
#include <Wire.h>
#include <LoRa.h>
#include <Adafruit_BME280.h>

#include "config.h"
#include "packet.h"
#include "median.h"
#include "aq_logic.h"
#include "radio.h"

// ---------------- Settings taken from config.h ----------------

static const AqParams   RULE   = {AQ_T135, AQ_HYSTERESIS, AQ_N_ON, AQ_M_OFF};
static const CompCoeffs COEFFS = {COMP_B0, COMP_B1, COMP_B2};

// ---------------- State ----------------

static Adafruit_BME280 bme;
static uint8_t  bme_addr = 0;        // I2C address in use; 0 = not found

static bool     radio_ok = false;
static AqRule   rule;
static StuckDetector mq_stuck;
static bool     warming_up = true;

static uint16_t seq = 0;             // sequence number of the next packet
static uint32_t last_cycle_ms = 0;
static uint32_t last_tx_ms = 0;
static bool     sent_any = false;
static uint8_t  last_sent_flags = 0;

// ---------------- BME280 helpers ----------------

// Try 0x76 first, then 0x77. Sets bme_addr (0 if neither answers).
static void bme_try_begin()
{
    bme_addr = 0;
    if (bme.begin(BME280_ADDR_1)) {
        bme_addr = BME280_ADDR_1;
    } else if (bme.begin(BME280_ADDR_2)) {
        bme_addr = BME280_ADDR_2;
    }
}

// True if the sensor acknowledges its I2C address right now.
static bool bme_responds()
{
    Wire.beginTransmission(bme_addr);
    return Wire.endTransmission() == 0;   // 0 = ACK received
}

// ---------------- Serial CSV ----------------

static void print_csv_header()
{
    Serial.println(F("t_ms,adc_raw,adc_med,temp_c,rh_pct,r_comp,abnormal,mq_fault,bme_fault,warmup,seq_sent"));
}

// ---------------- Packet sending ----------------

static void send_packet(float a135, float t, float rh, bool bme_ok, uint8_t flags)
{
    Packet p;
    p.node_id   = NODE_ID;
    p.seq       = seq;
    p.flags     = flags;
    p.mq135_adc = (uint16_t)(a135 + 0.5f);                    // round to nearest
    if (bme_ok) {
        p.temp_dC  = (int16_t)lroundf(t * 10.0f);             // 23.45 C -> 235
        p.hum_dPct = (uint16_t)lroundf(rh * 10.0f);
    } else {
        p.temp_dC  = PKT_TEMP_INVALID;                        // fixed "no data" values
        p.hum_dPct = PKT_HUM_INVALID;
    }

    uint8_t buf[PKT_LEN];
    packet_pack(&p, buf);

    LoRa.beginPacket();
    LoRa.write(buf, PKT_LEN);
    LoRa.endPacket();             // waits until the packet has been sent (~40 ms at SF7)
}

// ---------------- One measurement cycle ----------------

static void run_cycle(uint32_t now)
{
    // 1. Sampling. adc_raw keeps the first, unfiltered sample for the log
    //    (the PC replay uses it for the "no filter" baseline).
    float adc[SAMPLES_PER_CYCLE], tmp[SAMPLES_PER_CYCLE], hum[SAMPLES_PER_CYCLE];

    if (bme_addr == 0) bme_try_begin();   // retry a missing sensor every cycle

    for (uint8_t i = 0; i < SAMPLES_PER_CYCLE; i++) {
        adc[i] = analogRead(PIN_MQ135);
        tmp[i] = bme_addr ? bme.readTemperature() : NAN;
        hum[i] = bme_addr ? bme.readHumidity()    : NAN;
        if (i + 1 < SAMPLES_PER_CYCLE) delay(SAMPLE_GAP_MS);
    }
    float adc_raw = adc[0];
    float a135 = median_f(adc, SAMPLES_PER_CYCLE);
    float t    = median_f(tmp, SAMPLES_PER_CYCLE);
    float rh   = median_f(hum, SAMPLES_PER_CYCLE);

    // 2. Faults.
    bool mq_fault = stuck_update(&mq_stuck, (uint16_t)a135,
                                 MQ135_ADC_MIN, MQ135_ADC_MAX, MQ135_STUCK_CYCLES);

    bool bme_ok = bme_addr != 0 && bme_responds() && bme_values_valid(t, rh);
    if (!bme_ok) {
        bme_addr = 0;             // force a fresh begin() next cycle
        t  = NAN;                 // never use bad values for compensation
        rh = NAN;
    }

    // Warm-up ends once, then stays off (a latch, so millis() wrap is harmless).
    if (warming_up && now >= MQ135_WARMUP_S * 1000UL) warming_up = false;

    // 3. Compensation (falls back to the constant baseline if BME280 faulty).
    float r = aq_compensate(a135, t, rh, bme_ok, &COEFFS);

    // 4. Rule. Skipped while warming up or with a stuck MQ-135, so the state
    //    is held: a fault never clears an alert that is already active.
    if (!warming_up && !mq_fault) {
        aq_rule_update(&rule, &RULE, r);
    }

    uint8_t flags = 0;
    if (rule.abnormal) flags |= PKT_FLAG_AQ_ABNORMAL;
    if (mq_fault)      flags |= PKT_FLAG_MQ_FAULT;
    if (!bme_ok)       flags |= PKT_FLAG_BME_FAULT;
    if (warming_up)    flags |= PKT_FLAG_WARMUP;

    // 5. Decide whether a packet goes out this cycle.
    uint32_t since_tx = now - last_tx_ms;
    bool periodic = since_tx >= TX_PERIOD_MS;
    bool changed  = flags != last_sent_flags && since_tx >= TX_MIN_GAP_MS;
    bool send_now = radio_ok && (!sent_any || periodic || changed);

    // 6. CSV row: raw, filtered and compensated values plus state.
    //    Printed BEFORE sending, so a PC timestamp on this line marks the
    //    start of the transmission (used for latency in link_stats.py).
    Serial.print(now);                 Serial.print(',');
    Serial.print((int)adc_raw);        Serial.print(',');
    Serial.print(a135, 1);             Serial.print(',');
    Serial.print(t, 2);                Serial.print(',');   // prints "nan" if invalid
    Serial.print(rh, 2);               Serial.print(',');
    Serial.print(r, 1);                Serial.print(',');
    Serial.print(rule.abnormal ? 1 : 0); Serial.print(',');
    Serial.print(mq_fault ? 1 : 0);    Serial.print(',');
    Serial.print(bme_ok ? 0 : 1);      Serial.print(',');
    Serial.print(warming_up ? 1 : 0);  Serial.print(',');
    if (send_now) Serial.print(seq);   // seq_sent column; empty if nothing sent
    Serial.println();
    Serial.flush();                    // finish printing before the radio starts

    // 7. Send.
    if (send_now) {
        send_packet(a135, t, rh, bme_ok, flags);
        seq++;                         // wraps 65535 -> 0 on its own
        last_tx_ms      = now;
        last_sent_flags = flags;
        sent_any        = true;
    }
}

// ---------------- Arduino entry points ----------------

void setup()
{
    Serial.begin(115200);
    Wire.begin();

    aq_rule_init(&rule);
    stuck_init(&mq_stuck);

    // Lines starting with '#' are comments; the analysis scripts skip them.
    bme_try_begin();
    if (bme_addr) {
        Serial.print(F("# BME280 found at 0x"));
        Serial.println(bme_addr, HEX);
    } else {
        Serial.println(F("# BME280 NOT found (tried 0x76 and 0x77)"));
    }

    radio_ok = radio_begin();
    Serial.println(radio_ok ? F("# LoRa OK") : F("# LoRa init FAILED - logging only"));

    print_csv_header();
}

void loop()
{
    uint32_t now = millis();
    if (now - last_cycle_ms >= CYCLE_PERIOD_MS) {
        last_cycle_ms = now;
        run_cycle(now);
    }
}
