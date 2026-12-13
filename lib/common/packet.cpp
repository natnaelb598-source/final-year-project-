#include "packet.h"
#include "crc8.h"

// Write a 16-bit value as two bytes, most significant first.
static void put_u16(uint8_t *dst, uint16_t v)
{
    dst[0] = (uint8_t)(v >> 8);
    dst[1] = (uint8_t)(v & 0xFF);
}

// Read two bytes (most significant first) back into a 16-bit value.
static uint16_t get_u16(const uint8_t *src)
{
    return (uint16_t)(((uint16_t)src[0] << 8) | src[1]);
}

void packet_pack(const Packet *p, uint8_t buf[PKT_LEN])
{
    buf[0] = PKT_START;
    buf[1] = p->node_id;
    put_u16(&buf[2], p->seq);
    buf[4] = p->flags & 0x0F;                 // reserved bits b4-b7 always 0
    put_u16(&buf[5], p->mq135_adc);
    put_u16(&buf[7], (uint16_t)p->temp_dC);   // int16 sent as its two's-complement bits
    put_u16(&buf[9], p->hum_dPct);
    buf[11] = crc8(buf, 11);                  // CRC over bytes 0-10
}

PacketResult packet_unpack(const uint8_t *buf, size_t len,
                           uint8_t expected_node, Packet *out)
{
    if (len != PKT_LEN)             return PKT_ERR_LENGTH;
    if (buf[0] != PKT_START)        return PKT_ERR_START;
    // CRC is checked before the node ID, so a corrupted node byte is
    // reported as a CRC error rather than as "wrong node".
    if (crc8(buf, 11) != buf[11])   return PKT_ERR_CRC;
    if (buf[1] != expected_node)    return PKT_ERR_NODE;

    out->node_id   = buf[1];
    out->seq       = get_u16(&buf[2]);
    out->flags     = buf[4];
    out->mq135_adc = get_u16(&buf[5]);
    out->temp_dC   = (int16_t)get_u16(&buf[7]);
    out->hum_dPct  = get_u16(&buf[9]);
    return PKT_OK;
}
