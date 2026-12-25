#include <stdio.h>
#include "bytepack.h"

#include "check.h"

int main(void)
{
    uint8_t b[4];

    bytes_put_le(b, 0x1234u, 2);
    CHECK(b[0] == 0x34 && b[1] == 0x12);
    CHECK(bytes_get_le(b, 2) == 0x1234u);

    bytes_put_be(b, 0x1234u, 2);
    CHECK(b[0] == 0x12 && b[1] == 0x34);
    CHECK(bytes_get_be(b, 2) == 0x1234u);

    bytes_put_le(b, 0xA1B2C3D4u, 4);
    CHECK(b[0] == 0xD4 && b[3] == 0xA1);
    CHECK(bytes_get_le(b, 4) == 0xA1B2C3D4u);
    CHECK(bytes_get_be(b, 4) == 0xD4C3B2A1u);

    bytes_put_le(b, 0x1FFu, 1);                      /* truncated to the low byte */
    CHECK(b[0] == 0xFF);
    bytes_put_be(b, 0xABCDu, 1);
    CHECK(b[0] == 0xCD);
    return 0;
}
