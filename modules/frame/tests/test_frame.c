#include <stdio.h>
#include <string.h>
#include "crc16.h"
#include "frame.h"

#include "check.h"

int main(void)
{
    static const uint8_t pl[3] = { 0x01, 0xE8, 0x03 };
    uint8_t out[16];
    uint16_t c;
    size_t n;

    /* sensor-style frame: magic 0xA5, len 3 */
    n = frame_build(out, sizeof out, 0xA5u, pl, 3u, &CRC16_CCITT_FALSE);
    CHECK(n == 7u);
    CHECK(out[0] == 0xA5u && out[1] == 3u);
    CHECK(memcmp(&out[2], pl, 3u) == 0);
    c = crc16_calc(&CRC16_CCITT_FALSE, &out[1], 4u);
    CHECK(out[5] == (uint8_t)(c >> 8) && out[6] == (uint8_t)c);       /* CRC big endian, over len..payload */

    /* zero-length payload: CRC covers the length byte only */
    n = frame_build(out, sizeof out, 0x11u, pl, 0u, &CRC16_MODBUS);
    CHECK(n == 4u && out[1] == 0u);
    c = crc16_calc(&CRC16_MODBUS, &out[1], 1u);
    CHECK(out[2] == (uint8_t)(c >> 8) && out[3] == (uint8_t)c);

    /* too small: nothing is written */
    memset(out, 0x5C, sizeof out);
    CHECK(frame_build(out, 6u, 0xA5u, pl, 3u, &CRC16_CCITT_FALSE) == 0u);
    CHECK(out[0] == 0x5C);
    return 0;
}
