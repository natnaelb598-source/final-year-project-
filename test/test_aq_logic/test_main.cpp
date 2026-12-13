// Unit tests for the transmitter logic: median, compensation, the
// air-quality rule, the MQ-135 stuck detector and BME280 validation.
#include <unity.h>
#include <math.h>
#include "aq_logic.h"
#include "median.h"

void setUp(void) {}
void tearDown(void) {}

// Rule parameters used by the tests (not the config.h placeholders).
static const AqParams P = {100.0f, 10.0f, 3, 3};   // T135=100, hyst=10, N=M=3

// ---------- median ----------

static void test_median_odd(void)
{
    float v[5] = {9, 1, 5, 3, 7};
    TEST_ASSERT_EQUAL_FLOAT(5, median_f(v, 5));
}

static void test_median_rejects_single_spike(void)
{
    float v[5] = {200, 201, 1023, 199, 202};
    TEST_ASSERT_EQUAL_FLOAT(201, median_f(v, 5));
}

// ---------- compensation ----------

static void test_compensation_constant_baseline(void)
{
    CompCoeffs c = {50.0f, 0.0f, 0.0f};
    TEST_ASSERT_EQUAL_FLOAT(150.0f, aq_compensate(200.0f, 25.0f, 60.0f, true, &c));
}

static void test_compensation_uses_t_and_rh(void)
{
    CompCoeffs c = {10.0f, 2.0f, 0.5f};    // B = 10 + 2*25 + 0.5*60 = 90
    TEST_ASSERT_EQUAL_FLOAT(110.0f, aq_compensate(200.0f, 25.0f, 60.0f, true, &c));
}

static void test_compensation_off_when_bme_faulty(void)
{
    CompCoeffs c = {10.0f, 2.0f, 0.5f};    // only b0 used
    TEST_ASSERT_EQUAL_FLOAT(190.0f, aq_compensate(200.0f, NAN, NAN, false, &c));
}

// ---------- air-quality rule ----------

static void test_rule_needs_n_in_a_row(void)
{
    AqRule r;
    aq_rule_init(&r);
    TEST_ASSERT_FALSE(aq_rule_update(&r, &P, 150));
    TEST_ASSERT_FALSE(aq_rule_update(&r, &P, 150));
    TEST_ASSERT_TRUE(aq_rule_update(&r, &P, 150));   // 3rd in a row -> change
    TEST_ASSERT_TRUE(r.abnormal);
}

static void test_rule_interrupted_run_restarts(void)
{
    AqRule r;
    aq_rule_init(&r);
    aq_rule_update(&r, &P, 150);
    aq_rule_update(&r, &P, 150);
    aq_rule_update(&r, &P, 100);                     // equal to T135 is NOT above
    aq_rule_update(&r, &P, 150);
    aq_rule_update(&r, &P, 150);
    TEST_ASSERT_FALSE(r.abnormal);
    aq_rule_update(&r, &P, 150);
    TEST_ASSERT_TRUE(r.abnormal);
}

static void enter_abnormal(AqRule *r)
{
    aq_rule_init(r);
    for (int i = 0; i < 3; i++) aq_rule_update(r, &P, 150);
}

static void test_rule_hysteresis_band_does_not_clear(void)
{
    AqRule r;
    enter_abnormal(&r);
    // 95 is below T135 but not below T135 - hyst = 90: must stay ABNORMAL.
    for (int i = 0; i < 10; i++) aq_rule_update(&r, &P, 95);
    TEST_ASSERT_TRUE(r.abnormal);
}

static void test_rule_clears_after_m_below(void)
{
    AqRule r;
    enter_abnormal(&r);
    TEST_ASSERT_FALSE(aq_rule_update(&r, &P, 80));
    TEST_ASSERT_FALSE(aq_rule_update(&r, &P, 80));
    TEST_ASSERT_TRUE(aq_rule_update(&r, &P, 80));
    TEST_ASSERT_FALSE(r.abnormal);
}

static void test_rule_clear_run_restarts(void)
{
    AqRule r;
    enter_abnormal(&r);
    aq_rule_update(&r, &P, 80);
    aq_rule_update(&r, &P, 80);
    aq_rule_update(&r, &P, 95);                      // inside band: restart count
    aq_rule_update(&r, &P, 80);
    aq_rule_update(&r, &P, 80);
    TEST_ASSERT_TRUE(r.abnormal);
}

// ---------- MQ-135 stuck detector ----------

static void test_stuck_at_zero_after_limit(void)
{
    StuckDetector s;
    stuck_init(&s);
    TEST_ASSERT_FALSE(stuck_update(&s, 0, 0, 1023, 3));
    TEST_ASSERT_FALSE(stuck_update(&s, 0, 0, 1023, 3));
    TEST_ASSERT_TRUE(stuck_update(&s, 0, 0, 1023, 3));
}

static void test_stuck_at_max_and_recovers(void)
{
    StuckDetector s;
    stuck_init(&s);
    for (int i = 0; i < 5; i++) stuck_update(&s, 1023, 0, 1023, 3);
    TEST_ASSERT_TRUE(s.fault);
    TEST_ASSERT_FALSE(stuck_update(&s, 300, 0, 1023, 3));
}

static void test_normal_values_never_stuck(void)
{
    StuckDetector s;
    stuck_init(&s);
    for (int i = 0; i < 10; i++) stuck_update(&s, 1, 0, 1023, 3);
    TEST_ASSERT_FALSE(s.fault);
}

// ---------- BME280 validation ----------

static void test_bme_validation(void)
{
    TEST_ASSERT_TRUE(bme_values_valid(25.0f, 50.0f));
    TEST_ASSERT_FALSE(bme_values_valid(NAN, 50.0f));
    TEST_ASSERT_FALSE(bme_values_valid(25.0f, NAN));
    TEST_ASSERT_FALSE(bme_values_valid(-145.0f, 50.0f));   // typical "no sensor" garbage
    TEST_ASSERT_FALSE(bme_values_valid(25.0f, 100.5f));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_median_odd);
    RUN_TEST(test_median_rejects_single_spike);
    RUN_TEST(test_compensation_constant_baseline);
    RUN_TEST(test_compensation_uses_t_and_rh);
    RUN_TEST(test_compensation_off_when_bme_faulty);
    RUN_TEST(test_rule_needs_n_in_a_row);
    RUN_TEST(test_rule_interrupted_run_restarts);
    RUN_TEST(test_rule_hysteresis_band_does_not_clear);
    RUN_TEST(test_rule_clears_after_m_below);
    RUN_TEST(test_rule_clear_run_restarts);
    RUN_TEST(test_stuck_at_zero_after_limit);
    RUN_TEST(test_stuck_at_max_and_recovers);
    RUN_TEST(test_normal_values_never_stuck);
    RUN_TEST(test_bme_validation);
    return UNITY_END();
}
