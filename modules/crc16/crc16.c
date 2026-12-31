#include "crc16.h"

const crc16_spec_t CRC16_CCITT_FALSE = { .poly = 0x1021u, .init = 0xFFFFu, .xorout = 0u, .reflected = 0u };
const crc16_spec_t CRC16_MODBUS = { .poly = 0xA001u, .init = 0xFFFFu, .xorout = 0u, .reflected = 1u };

static uint16_t shift(const crc16_spec_t *spec, uint16_t crc, unsigned bits)
{
    while (bits--) {
        if (spec->reflected) crc = (crc & 1u) ? (uint16_t)((crc >> 1) ^ spec->poly) : (uint16_t)(crc >> 1);
        else crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ spec->poly) : (uint16_t)(crc << 1);
    }
    return crc;
}

uint16_t crc16_calc(const crc16_spec_t *spec, const uint8_t *data, size_t len)
{
    uint16_t crc = spec->init, t[16];
    int fast = len >= 32u;          /* building the table costs about as much as 8 bytes */
    if (fast) for (unsigned i = 0; i < 16u; i++) t[i] = shift(spec, (uint16_t)(spec->reflected ? i : i << 12), 4);
    while (len--) {
        crc ^= spec->reflected ? *data++ : (uint16_t)((uint16_t)*data++ << 8);
        if (!fast) { crc = shift(spec, crc, 8); continue; }
        for (unsigned k = 0; k < 2u; k++)
            crc = spec->reflected ? (uint16_t)((crc >> 4) ^ t[crc & 15u]) : (uint16_t)((uint16_t)(crc << 4) ^ t[crc >> 12]);
    }
    return (uint16_t)(crc ^ spec->xorout);
}
