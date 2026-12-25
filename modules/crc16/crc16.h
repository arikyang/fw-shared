#ifndef CRC16_H
#define CRC16_H
#include <stddef.h>
#include <stdint.h>

/*
 * Parametric CRC-16. For reflected == 1 the input and output are bit-reflected
 * (LSB first) and poly must be given in reflected form (0x8005 -> 0xA001).
 * Only the reflected-in == reflected-out case is supported.
 */
typedef struct {
    uint16_t poly;
    uint16_t init;
    uint16_t xorout;
    uint8_t  reflected;
} crc16_spec_t;

extern const crc16_spec_t CRC16_CCITT_FALSE;   /* poly 0x1021, init 0xFFFF, no reflection, no final XOR */
extern const crc16_spec_t CRC16_MODBUS;        /* poly 0x8005, init 0xFFFF, reflected */

uint16_t crc16_calc(const crc16_spec_t *spec, const uint8_t *data, size_t len);

#endif
