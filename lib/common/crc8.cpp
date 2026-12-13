#include "crc8.h"

uint8_t crc8(const uint8_t *data, size_t len)
{
    uint8_t crc = 0x00;                      // initial value

    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];                      // bring the next byte in

        // Process the 8 bits of this byte, most significant first.
        for (uint8_t bit = 0; bit < 8; bit++) {
            if (crc & 0x80) {
                crc = (uint8_t)((crc << 1) ^ 0x07);  // top bit set: shift and XOR polynomial
            } else {
                crc = (uint8_t)(crc << 1);           // top bit clear: just shift
            }
        }
    }
    return crc;
}
