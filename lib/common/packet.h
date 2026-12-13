// packet.h - the 12-byte radio packet shared by TX and RX.
//
//  byte  0      start byte 0xA5
//  byte  1      node ID
//  bytes 2-3    sequence number   uint16, big-endian
//  byte  4      flags (see PKT_FLAG_*)
//  bytes 5-6    MQ-135 filtered ADC  uint16, big-endian
//  bytes 7-8    temperature       int16, big-endian, units of 0.1 degC
//  bytes 9-10   humidity          uint16, big-endian, units of 0.1 %RH
//  byte  11     CRC-8 (poly 0x07) over bytes 0-10
//
// All multi-byte fields are big-endian (most significant byte first).

#pragma once

#include <stddef.h>
#include <stdint.h>

#define PKT_LEN    12
#define PKT_START  0xA5

// Flag bits (byte 4). Bits 4-7 are reserved and sent as 0.
#define PKT_FLAG_AQ_ABNORMAL  0x01   // b0: air quality abnormal
#define PKT_FLAG_MQ_FAULT     0x02   // b1: MQ-135 fault
#define PKT_FLAG_BME_FAULT    0x04   // b2: BME280 fault
#define PKT_FLAG_WARMUP       0x08   // b3: MQ-135 still warming up

// Fixed "invalid" values sent when the BME280 is faulty.
#define PKT_TEMP_INVALID  ((int16_t)-32768)  // 0x8000
#define PKT_HUM_INVALID   ((uint16_t)0xFFFF)

// Packet contents in normal C types (before packing / after unpacking).
struct Packet {
    uint8_t  node_id;
    uint16_t seq;
    uint8_t  flags;
    uint16_t mq135_adc;
    int16_t  temp_dC;     // temperature x 10
    uint16_t hum_dPct;    // humidity x 10
};

// Result of checking a received buffer.
enum PacketResult {
    PKT_OK = 0,
    PKT_ERR_LENGTH,     // not exactly PKT_LEN bytes
    PKT_ERR_START,      // byte 0 is not 0xA5
    PKT_ERR_CRC,        // CRC does not match
    PKT_ERR_NODE        // valid packet, but from another node
};

// Fill buf[0..11] from p, including start byte and CRC.
void packet_pack(const Packet *p, uint8_t buf[PKT_LEN]);

// Check buf and, only if it is valid, copy the fields into *out.
// expected_node is the node ID we accept.
PacketResult packet_unpack(const uint8_t *buf, size_t len,
                           uint8_t expected_node, Packet *out);
