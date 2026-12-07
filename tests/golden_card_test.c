/* Shuffle Time card faces (src/platform/golden/golden_bustup.c p4_golden_card_to_ps2): synthetic data only. */
#include "../src/platform/golden/golden_bustup.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)
static void w16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void w32(uint8_t *p, uint32_t v) { w16(p, v); w16(p + 2, v >> 16); }
int main(void)
{
    enum { W = 16, H = 16 };
    static uint8_t tmx[0x40 + 4 * W * H];
    uint8_t *out;
    size_t out_size;
    char reason[200];
    memset(tmx, 0, sizeof tmx);
    w16(tmx, 2); w32(tmx + 4, (uint32_t)sizeof tmx); memcpy(tmx + 8, "TMX0", 4);
    w16(tmx + 0x10, 0); w16(tmx + 0x12, W); w16(tmx + 0x14, H); tmx[0x16] = 0;
    for (unsigned y = 0; y < H; ++y)
        for (unsigned x = 0; x < W; ++x) {
            uint8_t *p = tmx + 0x40 + 4 * (y * W + x);
            if (x >= 4 && x < 12 && y >= 4 && y < 12) { p[0] = 200; p[1] = 100; p[2] = 50; p[3] = 0x80; }   /* an opaque 8 x 8 square in the middle */
        }
    const int src[4] = {4, 4, 12, 12}, dst[4] = {0, 2, 4, 6};
    CHECK(!p4_golden_card_to_ps2(tmx, sizeof tmx, src, 8, 8, dst, &out, &out_size, reason, sizeof reason));
    CHECK(out_size == 0x40 + 1024 + 64 && !memcmp(out + 8, "TMX0", 4) && out[0x16] == 0x13 && out[0x12] == 8 && out[0x14] == 8);
    const uint8_t *pix = out + 0x40 + 1024;
    CHECK(pix[0] == 0 && pix[7] == 0 && pix[2 * 8 + 0] != 0 && pix[5 * 8 + 3] != 0 && pix[6 * 8 + 0] == 0 && pix[2 * 8 + 4] == 0);   /* index 0 = transparent outside the rectangle, the square inside */
    free(out);
    const int bad[4] = {4, 4, 40, 12};
    CHECK(p4_golden_card_to_ps2(tmx, sizeof tmx, bad, 8, 8, dst, &out, &out_size, reason, sizeof reason) && strstr(reason, "rectangle"));
    CHECK(p4_golden_card_to_ps2(tmx, sizeof tmx - 4, src, 8, 8, dst, &out, &out_size, reason, sizeof reason) && strstr(reason, "whole"));
    printf("golden_card: ok\n");
    return 0;
}
