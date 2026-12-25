#include <stdio.h>
#include <string.h>
#include "crc16.h"
#include "check.h"

static const crc16_spec_t CRC16_ARC = { .poly = 0xA001u, .init = 0u, .xorout = 0u, .reflected = 1u };

static int expect(const char *what, uint16_t got, uint16_t want)
{
    CHECK_AS(got == want, "%s", what);
    return 0;
}

int main(void)
{
    const uint8_t check[] = "123456789";
    if (expect("CCITT-FALSE check", crc16_calc(&CRC16_CCITT_FALSE, check, 9), 0x29B1u)) return 1;
    if (expect("MODBUS check", crc16_calc(&CRC16_MODBUS, check, 9), 0x4B37u)) return 1;
    if (expect("ARC check", crc16_calc(&CRC16_ARC, check, 9), 0xBB3Du)) return 1;
    if (expect("empty input returns init", crc16_calc(&CRC16_CCITT_FALSE, check, 0), 0xFFFFu)) return 1;

    /* xorout is applied last */
    crc16_spec_t x = CRC16_CCITT_FALSE;
    x.xorout = 0xFFFFu;
    if (expect("xorout", crc16_calc(&x, check, 9), (uint16_t)(0x29B1u ^ 0xFFFFu))) return 1;
    return 0;
}
