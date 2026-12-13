// Unit tests for the receiver logic: link state machine, lost-packet
// counting, output-mode priority and LED/buzzer patterns.
#include <unity.h>
#include "config.h"
#include "packet.h"
#include "rx_logic.h"

void setUp(void) {}
void tearDown(void) {}

static const uint32_t TOUT = 30000;

// ---------- link state machine ----------

static void test_starts_in_init(void)
{
    RxLink l;
    rx_link_init(&l, 0);
    TEST_ASSERT_EQUAL(LINK_INIT, l.state);
    TEST_ASSERT_FALSE(rx_link_tick(&l, TOUT - 1, TOUT));
    TEST_ASSERT_EQUAL(LINK_INIT, l.state);
}

static void test_init_times_out_without_packets(void)
{
    RxLink l;
    rx_link_init(&l, 0);
    TEST_ASSERT_TRUE(rx_link_tick(&l, TOUT, TOUT));
    TEST_ASSERT_EQUAL(LINK_COMM_FAULT, l.state);
}

static void test_packet_makes_active_and_resets_timer(void)
{
    RxLink l;
    rx_link_init(&l, 0);
    rx_link_on_packet(&l, 0, 1000);
    TEST_ASSERT_EQUAL(LINK_ACTIVE, l.state);
    rx_link_tick(&l, 1000 + TOUT - 1, TOUT);         // just inside the timeout
    TEST_ASSERT_EQUAL(LINK_ACTIVE, l.state);
    rx_link_on_packet(&l, 1, 20000);                 // timer restarts here
    rx_link_tick(&l, 20000 + TOUT - 1, TOUT);
    TEST_ASSERT_EQUAL(LINK_ACTIVE, l.state);
    TEST_ASSERT_TRUE(rx_link_tick(&l, 20000 + TOUT, TOUT));
    TEST_ASSERT_EQUAL(LINK_COMM_FAULT, l.state);
}

static void test_first_packet_after_fault_recovers(void)
{
    RxLink l;
    rx_link_init(&l, 0);
    rx_link_on_packet(&l, 0, 0);
    rx_link_tick(&l, TOUT, TOUT);
    TEST_ASSERT_EQUAL(LINK_COMM_FAULT, l.state);
    rx_link_on_packet(&l, 5, TOUT + 100);
    TEST_ASSERT_EQUAL(LINK_ACTIVE, l.state);
    TEST_ASSERT_EQUAL_UINT32(100, rx_link_age_ms(&l, TOUT + 200));
}

static void test_timeout_survives_millis_wrap(void)
{
    RxLink l;
    rx_link_init(&l, 0);
    uint32_t t0 = 0xFFFFF000UL;                      // 4096 ms before wrap
    rx_link_on_packet(&l, 0, t0);
    rx_link_tick(&l, t0 + 10000, TOUT);              // wrapped past 0
    TEST_ASSERT_EQUAL(LINK_ACTIVE, l.state);
    rx_link_tick(&l, t0 + TOUT, TOUT);
    TEST_ASSERT_EQUAL(LINK_COMM_FAULT, l.state);
}

// ---------- lost-packet counting ----------

static void test_no_loss_for_consecutive_seq(void)
{
    RxLink l;
    rx_link_init(&l, 0);
    for (uint16_t s = 10; s < 20; s++) rx_link_on_packet(&l, s, s * 1000);
    TEST_ASSERT_EQUAL_UINT32(10, l.received);
    TEST_ASSERT_EQUAL_UINT32(0, l.lost);
}

static void test_gap_counts_lost(void)
{
    RxLink l;
    rx_link_init(&l, 0);
    rx_link_on_packet(&l, 1, 0);
    TEST_ASSERT_EQUAL_UINT16(3, rx_link_on_packet(&l, 5, 1));   // 2,3,4 lost
    TEST_ASSERT_EQUAL_UINT32(3, l.lost);
}

static void test_seq_wraparound_is_not_loss(void)
{
    RxLink l;
    rx_link_init(&l, 0);
    rx_link_on_packet(&l, 65535, 0);
    TEST_ASSERT_EQUAL_UINT16(0, rx_link_on_packet(&l, 0, 1));
    TEST_ASSERT_EQUAL_UINT32(0, l.lost);
}

static void test_tx_restart_is_not_loss(void)
{
    RxLink l;
    rx_link_init(&l, 0);
    rx_link_on_packet(&l, 500, 0);
    TEST_ASSERT_EQUAL_UINT16(0, rx_link_on_packet(&l, 0, 1));   // TX rebooted
    TEST_ASSERT_EQUAL_UINT32(0, l.lost);
}

// ---------- output mode priority ----------

static void test_mode_priority(void)
{
    TEST_ASSERT_EQUAL(OUT_WAITING, rx_select_mode(LINK_INIT, PKT_FLAG_AQ_ABNORMAL));
    TEST_ASSERT_EQUAL(OUT_COMM_FAULT, rx_select_mode(LINK_COMM_FAULT, PKT_FLAG_AQ_ABNORMAL));
    TEST_ASSERT_EQUAL(OUT_NORMAL, rx_select_mode(LINK_ACTIVE, 0));
    TEST_ASSERT_EQUAL(OUT_SENSOR_WARN, rx_select_mode(LINK_ACTIVE, PKT_FLAG_WARMUP));
    TEST_ASSERT_EQUAL(OUT_SENSOR_WARN, rx_select_mode(LINK_ACTIVE, PKT_FLAG_MQ_FAULT));
    TEST_ASSERT_EQUAL(OUT_SENSOR_WARN, rx_select_mode(LINK_ACTIVE, PKT_FLAG_BME_FAULT));
    // A fault must never hide an active alert.
    TEST_ASSERT_EQUAL(OUT_ABNORMAL,
        rx_select_mode(LINK_ACTIVE, PKT_FLAG_AQ_ABNORMAL | PKT_FLAG_BME_FAULT | PKT_FLAG_MQ_FAULT));
}

// ---------- output patterns ----------

static void test_normal_all_off(void)
{
    for (uint32_t t = 0; t < 10000; t += 50) {
        Outputs o = rx_outputs(OUT_NORMAL, t);
        TEST_ASSERT_FALSE(o.air_led || o.fault_led || o.buzzer);
    }
}

static void test_abnormal_pattern(void)
{
    Outputs o = rx_outputs(OUT_ABNORMAL, 0);
    TEST_ASSERT_TRUE(o.air_led);
    TEST_ASSERT_TRUE(o.buzzer);                      // beeps at once on entry
    TEST_ASSERT_FALSE(o.fault_led);
    o = rx_outputs(OUT_ABNORMAL, BEEP_ON_MS);
    TEST_ASSERT_TRUE(o.air_led);                     // LED steady
    TEST_ASSERT_FALSE(o.buzzer);                     // beep is short
    o = rx_outputs(OUT_ABNORMAL, BEEP_PERIOD_MS);
    TEST_ASSERT_TRUE(o.buzzer);                      // repeats
}

static void test_sensor_warn_blinks_silently(void)
{
    TEST_ASSERT_TRUE(rx_outputs(OUT_SENSOR_WARN, 0).air_led);
    TEST_ASSERT_FALSE(rx_outputs(OUT_SENSOR_WARN, SLOW_BLINK_MS).air_led);
    for (uint32_t t = 0; t < 10000; t += 50) {
        TEST_ASSERT_FALSE(rx_outputs(OUT_SENSOR_WARN, t).buzzer);
    }
}

static void test_comm_fault_pattern(void)
{
    Outputs o = rx_outputs(OUT_COMM_FAULT, 0);
    TEST_ASSERT_TRUE(o.fault_led);
    TEST_ASSERT_FALSE(o.air_led);                    // never looks "OK"
    TEST_ASSERT_TRUE(o.buzzer);
    TEST_ASSERT_FALSE(rx_outputs(OUT_COMM_FAULT, FAULT_FLASH_MS).fault_led);
    TEST_ASSERT_FALSE(rx_outputs(OUT_COMM_FAULT, ALT_TONE_ON_MS).buzzer);                    // gap
    TEST_ASSERT_TRUE(rx_outputs(OUT_COMM_FAULT, ALT_TONE_ON_MS + ALT_TONE_OFF_MS).buzzer);   // 2nd tone
    TEST_ASSERT_FALSE(rx_outputs(OUT_COMM_FAULT, 2 * ALT_TONE_ON_MS + ALT_TONE_OFF_MS).buzzer); // pause
    for (uint32_t t = 0; t < 10000; t += 50) {
        TEST_ASSERT_FALSE(rx_outputs(OUT_COMM_FAULT, t).air_led);
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_starts_in_init);
    RUN_TEST(test_init_times_out_without_packets);
    RUN_TEST(test_packet_makes_active_and_resets_timer);
    RUN_TEST(test_first_packet_after_fault_recovers);
    RUN_TEST(test_timeout_survives_millis_wrap);
    RUN_TEST(test_no_loss_for_consecutive_seq);
    RUN_TEST(test_gap_counts_lost);
    RUN_TEST(test_seq_wraparound_is_not_loss);
    RUN_TEST(test_tx_restart_is_not_loss);
    RUN_TEST(test_mode_priority);
    RUN_TEST(test_normal_all_off);
    RUN_TEST(test_abnormal_pattern);
    RUN_TEST(test_sensor_warn_blinks_silently);
    RUN_TEST(test_comm_fault_pattern);
    return UNITY_END();
}
