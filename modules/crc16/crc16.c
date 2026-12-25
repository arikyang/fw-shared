#include "crc16.h"

const crc16_spec_t CRC16_CCITT_FALSE = { .poly = 0x1021u, .init = 0xFFFFu, .xorout = 0u, .reflected = 0u };
const crc16_spec_t CRC16_MODBUS = { .poly = 0xA001u, .init = 0xFFFFu, .xorout = 0u, .reflected = 1u };

uint16_t crc16_calc(const crc16_spec_t *spec, const uint8_t *data, size_t len)
{
    uint16_t crc = spec->init;
    for (size_t i = 0; i < len; i++) {
        if (spec->reflected) {
            crc ^= data[i];
            for (unsigned b = 0; b < 8u; b++) {
                crc = (crc & 1u) ? (uint16_t)((crc >> 1) ^ spec->poly) : (uint16_t)(crc >> 1);
            }
        } else {
            crc ^= (uint16_t)((uint16_t)data[i] << 8);
            for (unsigned b = 0; b < 8u; b++) {
                crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ spec->poly) : (uint16_t)(crc << 1);
            }
        }
    }
    return (uint16_t)(crc ^ spec->xorout);
}
