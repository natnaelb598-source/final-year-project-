// Unit tests for CRC-8 and packet pack/unpack. Run on the PC:
//   pio test -e native
#include <unity.h>
#include <string.h>
#include "crc8.h"
#include "packet.h"

void setUp(void) {}
void tearDown(void) {}

// Standard check value for CRC-8 poly 0x07, init 0x00.
static void test_crc8_check_value(void)
{
    const uint8_t msg[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    TEST_ASSERT_EQUAL_HEX8(0xF4, crc8(msg, sizeof msg));
}

static void test_crc8_empty_is_zero(void)
{
    TEST_ASSERT_EQUAL_HEX8(0x00, crc8(NULL, 0));
}

static Packet sample_packet(void)
{
    Packet p;
    p.node_id   = 1;
    p.seq       = 0x1234;
    p.flags     = PKT_FLAG_AQ_ABNORMAL | PKT_FLAG_WARMUP;
    p.mq135_adc = 0x03FF;
    p.temp_dC   = -125;   // -12.5 degC
    p.hum_dPct  = 456;    // 45.6 %RH
    return p;
}

// Check the exact byte layout, including big-endian order.
static void test_pack_layout(void)
{
    Packet p = sample_packet();
    uint8_t buf[PKT_LEN];
    packet_pack(&p, buf);

    TEST_ASSERT_EQUAL_HEX8(0xA5, buf[0]);
    TEST_ASSERT_EQUAL_HEX8(0x01, buf[1]);
    TEST_ASSERT_EQUAL_HEX8(0x12, buf[2]);   // seq high byte first
    TEST_ASSERT_EQUAL_HEX8(0x34, buf[3]);
    TEST_ASSERT_EQUAL_HEX8(0x09, buf[4]);   // b0 | b3
    TEST_ASSERT_EQUAL_HEX8(0x03, buf[5]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, buf[6]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, buf[7]);   // -125 = 0xFF83
    TEST_ASSERT_EQUAL_HEX8(0x83, buf[8]);
    TEST_ASSERT_EQUAL_HEX8(0x01, buf[9]);   // 456 = 0x01C8
    TEST_ASSERT_EQUAL_HEX8(0xC8, buf[10]);
    TEST_ASSERT_EQUAL_HEX8(crc8(buf, 11), buf[11]);
}

static void test_round_trip(void)
{
    Packet in = sample_packet();
    uint8_t buf[PKT_LEN];
    packet_pack(&in, buf);

    Packet out;
    TEST_ASSERT_EQUAL(PKT_OK, packet_unpack(buf, PKT_LEN, 1, &out));
    TEST_ASSERT_EQUAL_UINT8(in.node_id, out.node_id);
    TEST_ASSERT_EQUAL_UINT16(in.seq, out.seq);
    TEST_ASSERT_EQUAL_UINT8(in.flags, out.flags);
    TEST_ASSERT_EQUAL_UINT16(in.mq135_adc, out.mq135_adc);
    TEST_ASSERT_EQUAL_INT16(in.temp_dC, out.temp_dC);
    TEST_ASSERT_EQUAL_UINT16(in.hum_dPct, out.hum_dPct);
}

static void test_round_trip_invalid_bme_values(void)
{
    Packet in = sample_packet();
    in.flags    = PKT_FLAG_BME_FAULT;
    in.temp_dC  = PKT_TEMP_INVALID;
    in.hum_dPct = PKT_HUM_INVALID;
    uint8_t buf[PKT_LEN];
    packet_pack(&in, buf);

    Packet out;
    TEST_ASSERT_EQUAL(PKT_OK, packet_unpack(buf, PKT_LEN, 1, &out));
    TEST_ASSERT_EQUAL_INT16(PKT_TEMP_INVALID, out.temp_dC);
    TEST_ASSERT_EQUAL_UINT16(PKT_HUM_INVALID, out.hum_dPct);
}

static void test_reserved_flag_bits_cleared(void)
{
    Packet p = sample_packet();
    p.flags = 0xF0 | PKT_FLAG_MQ_FAULT;
    uint8_t buf[PKT_LEN];
    packet_pack(&p, buf);
    TEST_ASSERT_EQUAL_HEX8(PKT_FLAG_MQ_FAULT, buf[4]);
}

static void test_reject_wrong_length(void)
{
    Packet p = sample_packet();
    uint8_t buf[PKT_LEN];
    packet_pack(&p, buf);
    Packet out;
    TEST_ASSERT_EQUAL(PKT_ERR_LENGTH, packet_unpack(buf, PKT_LEN - 1, 1, &out));
    TEST_ASSERT_EQUAL(PKT_ERR_LENGTH, packet_unpack(buf, PKT_LEN + 1, 1, &out));
}

static void test_reject_bad_start(void)
{
    Packet p = sample_packet();
    uint8_t buf[PKT_LEN];
    packet_pack(&p, buf);
    buf[0] = 0x5A;
    Packet out;
    TEST_ASSERT_EQUAL(PKT_ERR_START, packet_unpack(buf, PKT_LEN, 1, &out));
}

// Flipping any single bit in bytes 1-11 must be caught by the CRC.
static void test_reject_any_single_bit_error(void)
{
    Packet p = sample_packet();
    uint8_t good[PKT_LEN];
    packet_pack(&p, good);

    for (int byte = 1; byte < PKT_LEN; byte++) {
        for (int bit = 0; bit < 8; bit++) {
            uint8_t buf[PKT_LEN];
            memcpy(buf, good, PKT_LEN);
            buf[byte] ^= (uint8_t)(1 << bit);
            Packet out;
            TEST_ASSERT_EQUAL(PKT_ERR_CRC, packet_unpack(buf, PKT_LEN, 1, &out));
        }
    }
}

static void test_reject_other_node(void)
{
    Packet p = sample_packet();
    p.node_id = 2;
    uint8_t buf[PKT_LEN];
    packet_pack(&p, buf);
    Packet out;
    TEST_ASSERT_EQUAL(PKT_ERR_NODE, packet_unpack(buf, PKT_LEN, 1, &out));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_crc8_check_value);
    RUN_TEST(test_crc8_empty_is_zero);
    RUN_TEST(test_pack_layout);
    RUN_TEST(test_round_trip);
    RUN_TEST(test_round_trip_invalid_bme_values);
    RUN_TEST(test_reserved_flag_bits_cleared);
    RUN_TEST(test_reject_wrong_length);
    RUN_TEST(test_reject_bad_start);
    RUN_TEST(test_reject_any_single_bit_error);
    RUN_TEST(test_reject_other_node);
    return UNITY_END();
}
