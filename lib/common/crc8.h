// crc8.h - CRC-8 with polynomial 0x07 (x^8 + x^2 + x + 1).
//
// Initial value 0x00, no reflection, no final XOR (the "CRC-8/SMBUS"
// variant). Check value: crc8("123456789") == 0xF4.

#pragma once

#include <stddef.h>
#include <stdint.h>

uint8_t crc8(const uint8_t *data, size_t len);
