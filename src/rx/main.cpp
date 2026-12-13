// Receiver: LoRa packet -> validate -> link state -> LEDs / buzzer / OLED.
//
// loop() never blocks (no delay()). Each pass it:
//   1. checks for a received packet and validates it (start byte, CRC, node ID)
//   2. updates the link state machine (INIT / ACTIVE / COMM_FAULT)
//   3. picks the output mode and sets LEDs and buzzer from millis()
//   4. refreshes the OLED and status line on their own timers

#include <Arduino.h>
#include <Wire.h>
#include <LoRa.h>

#include "config.h"
#include "packet.h"
#include "rx_logic.h"
#include "radio.h"

#if USE_OLED
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
static Adafruit_SSD1306 oled(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);  // -1: no reset pin
static bool oled_ok = false;
#endif

// ---------------- State ----------------

static RxLink   link_state;
static Packet   last_pkt;            // last VALID packet (only shown while ACTIVE)
static int      last_rssi = 0;
static float    last_snr  = 0;

static OutMode  mode = OUT_WAITING;
static uint32_t mode_since_ms = 0;   // when the current mode started
static uint32_t last_oled_ms = 0;
static uint32_t last_status_ms = 0;

// ---------------- Helpers ----------------

// Bytes free between the heap and the stack (AVR). The OLED buffer takes
// 1 KB of the Nano's 2 KB RAM, so this is checked once at start-up.
static int free_ram()
{
    extern int __heap_start, *__brkval;
    int top_of_stack;
    return (int)&top_of_stack - (__brkval == 0 ? (int)&__heap_start : (int)__brkval);
}

static const __FlashStringHelper *reject_reason(PacketResult r)
{
    switch (r) {
    case PKT_ERR_LENGTH: return F("length");
    case PKT_ERR_START:  return F("start byte");
    case PKT_ERR_CRC:    return F("crc");
    case PKT_ERR_NODE:   return F("node id");
    default:             return F("?");
    }
}

static void print_csv_header()
{
    Serial.println(F("rx_ms,seq,flags,abnormal,mq_fault,bme_fault,warmup,mq135_adc,temp_c,rh_pct,rssi,snr,lost_gap,lost_total,received"));
}

// Print 0.1-unit fixed-point values, or "nan" for the invalid marker.
static void print_temp(int16_t dC)
{
    if (dC == PKT_TEMP_INVALID) Serial.print(F("nan"));
    else                        Serial.print(dC / 10.0f, 1);
}

static void print_hum(uint16_t dPct)
{
    if (dPct == PKT_HUM_INVALID) Serial.print(F("nan"));
    else                         Serial.print(dPct / 10.0f, 1);
}

static void log_packet(uint32_t now, const Packet *p, uint16_t lost_gap)
{
    Serial.print(now);                                          Serial.print(',');
    Serial.print(p->seq);                                       Serial.print(',');
    Serial.print(p->flags);                                     Serial.print(',');
    Serial.print((p->flags & PKT_FLAG_AQ_ABNORMAL) ? 1 : 0);    Serial.print(',');
    Serial.print((p->flags & PKT_FLAG_MQ_FAULT) ? 1 : 0);       Serial.print(',');
    Serial.print((p->flags & PKT_FLAG_BME_FAULT) ? 1 : 0);      Serial.print(',');
    Serial.print((p->flags & PKT_FLAG_WARMUP) ? 1 : 0);         Serial.print(',');
    Serial.print(p->mq135_adc);                                 Serial.print(',');
    print_temp(p->temp_dC);                                     Serial.print(',');
    print_hum(p->hum_dPct);                                     Serial.print(',');
    Serial.print(last_rssi);                                    Serial.print(',');
    Serial.print(last_snr, 1);                                  Serial.print(',');
    Serial.print(lost_gap);                                     Serial.print(',');
    Serial.print(link_state.lost);                              Serial.print(',');
    Serial.println(link_state.received);
}

// ---------------- 1. Radio ----------------

static void check_radio(uint32_t now)
{
    int size = LoRa.parsePacket();          // 0 if nothing has arrived
    if (size == 0) return;

    // Read up to PKT_LEN + 1 bytes; anything longer is drained and rejected.
    uint8_t buf[PKT_LEN + 1];
    size_t n = 0;
    while (LoRa.available()) {
        int b = LoRa.read();
        if (n < sizeof buf) buf[n++] = (uint8_t)b;
    }
    last_rssi = LoRa.packetRssi();
    last_snr  = LoRa.packetSnr();

    Packet p;
    PacketResult res = packet_unpack(buf, (size_t)size, NODE_ID, &p);
    if (res != PKT_OK) {
        Serial.print(F("# rejected packet: "));
        Serial.println(reject_reason(res));
        return;                              // invalid packets do NOT reset the timeout
    }

    uint16_t lost_gap = rx_link_on_packet(&link_state, p.seq, now);
    last_pkt = p;
    log_packet(now, &p, lost_gap);
}

// ---------------- 4. OLED / status ----------------

#if USE_OLED
static void draw_oled(uint32_t now)
{
    if (!oled_ok) return;
    uint32_t age_s = rx_link_age_ms(&link_state, now) / 1000;

    oled.clearDisplay();
    oled.setTextColor(SSD1306_WHITE);
    oled.setCursor(0, 0);

    if (mode == OUT_WAITING) {
        oled.setTextSize(2);
        oled.println(F("WAITING"));
        oled.setTextSize(1);
        oled.print(F("no packet yet, "));
        oled.print(age_s);
        oled.println(F("s"));
    } else if (mode == OUT_COMM_FAULT) {
        // Never show old readings here - they could look current and safe.
        oled.setTextSize(2);
        oled.println(F("NO DATA"));
        oled.setTextSize(1);
        oled.println(F("Link lost"));
        if (link_state.have_seq) {
            oled.print(F("Last packet "));
            oled.print(age_s);
            oled.println(F("s ago"));
        } else {
            oled.println(F("No packet received"));
        }
    } else {
        // ACTIVE: show the fresh data.
        oled.setTextSize(2);
        oled.println((last_pkt.flags & PKT_FLAG_AQ_ABNORMAL) ? F("ABNORMAL") : F("AIR OK"));
        oled.setTextSize(1);
        oled.print(F("MQ135 "));
        oled.println(last_pkt.mq135_adc);
        if (last_pkt.flags & PKT_FLAG_BME_FAULT) {
            oled.println(F("T/RH: -- (BME fault)"));
        } else {
            oled.print(last_pkt.temp_dC / 10.0f, 1);
            oled.print(F("C  "));
            oled.print(last_pkt.hum_dPct / 10.0f, 1);
            oled.println(F("%RH"));
        }
        if (last_pkt.flags & PKT_FLAG_WARMUP)   oled.print(F("WARMUP "));
        if (last_pkt.flags & PKT_FLAG_MQ_FAULT) oled.print(F("MQ FAULT"));
        oled.println();
        oled.print(F("RSSI "));
        oled.print(last_rssi);
        oled.print(F(" SNR "));
        oled.println(last_snr, 1);
        oled.print(F("age "));
        oled.print(age_s);
        oled.print(F("s lost "));
        oled.println(link_state.lost);
    }
    oled.display();
}
#endif

// While there is no fresh data, say so on Serial too (comment line).
static void print_status(uint32_t now)
{
    if (mode != OUT_COMM_FAULT && mode != OUT_WAITING) return;
    Serial.print(F("# NO DATA, last packet age "));
    if (link_state.have_seq) {
        Serial.print(rx_link_age_ms(&link_state, now) / 1000);
        Serial.println(F(" s"));
    } else {
        Serial.println(F("- (none received)"));
    }
}

// ---------------- Arduino entry points ----------------

void setup()
{
    Serial.begin(115200);
    pinMode(PIN_BUZZER, OUTPUT);
    pinMode(PIN_LED_AIR, OUTPUT);
    pinMode(PIN_LED_FAULT, OUTPUT);

#if USE_OLED
    Wire.begin();
    oled_ok = oled.begin(SSD1306_SWITCHCAPVCC, OLED_I2C_ADDR);
    if (!oled_ok) Serial.println(F("# OLED not found - Serial only"));
#endif

    if (radio_begin()) {
        Serial.println(F("# LoRa OK"));
    } else {
        // Without a radio there can be no data: COMM_FAULT will follow after T_OUT.
        Serial.println(F("# LoRa init FAILED"));
    }

    Serial.print(F("# free RAM: "));
    Serial.println(free_ram());

    rx_link_init(&link_state, millis());
    mode_since_ms = millis();
    print_csv_header();
}

void loop()
{
    uint32_t now = millis();

    // 1. Packets.
    check_radio(now);

    // 2. Link timeout.
    if (rx_link_tick(&link_state, now, RX_TIMEOUT_MS)) {
        Serial.println(F("# COMM_FAULT: no valid packet within T_OUT"));
    }

    // 3. Output mode. Packet flags only count while the link is ACTIVE.
    OutMode new_mode = rx_select_mode(link_state.state, last_pkt.flags);
    if (new_mode != mode) {
        mode = new_mode;
        mode_since_ms = now;              // patterns restart, e.g. first beep at once
    }
    Outputs o = rx_outputs(mode, now - mode_since_ms);
    digitalWrite(PIN_LED_AIR,   o.air_led   ? HIGH : LOW);
    digitalWrite(PIN_LED_FAULT, o.fault_led ? HIGH : LOW);
    digitalWrite(PIN_BUZZER,    o.buzzer    ? HIGH : LOW);

    // 4. Display and status on their own timers.
#if USE_OLED
    if (now - last_oled_ms >= OLED_REFRESH_MS) {
        last_oled_ms = now;
        draw_oled(now);
    }
#endif
    if (now - last_status_ms >= SERIAL_STATUS_MS) {
        last_status_ms = now;
        print_status(now);
    }
}
