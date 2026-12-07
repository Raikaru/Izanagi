#ifndef P4_GOLDEN_BUSTUP_H
#define P4_GOLDEN_BUSTUP_H
/* Bust-up portraits (docs/golden_mode/specs/re/bustup-golden-vs-ps2.md): Golden's bustup/bN_M_K.bin (PAK v2, body 1024 x 1024 RGBA32) as the PS2 portrait loader's
 * BUSTUP/BN_M_K.BIN (PAK v1, one 512 x 256 PSMT8 body member). The body is placed on the PS2 canvas by the per-character transform of the specification (scale and
 * offset fitted on the silhouettes of the 782 shared names), box-filtered in premultiplied space and quantised to 255 colours plus a transparent index 0. The blink/talk
 * strip is not produced (the PS2 draws a body-only file without it). */
#include <stddef.h>
#include <stdint.h>

/* The transform of character `character`: PS2(X, Y) = Golden((X - tx) / s, (Y - ty) / s). A character without a fitted row gets the default (0.395, 57, -40). */
void p4_golden_bustup_transform(unsigned character, double *scale, int *tx, int *ty);

/* `suffix` is the lower-case "N_M_K" of the file name (member name "b<suffix>.tmx"). Returns 0 with a malloc'd PS2 BIN, 1 when the file is not a 1024 x 1024 RGBA32
 * body (the caller keeps its transparent shell), -1 with a reason on malformed input. */
int p4_golden_bustup_to_ps2(const uint8_t *bin, size_t size, unsigned character, const char *suffix, uint8_t **out, size_t *out_size, char *reason, size_t capacity);
/* Shuffle Time card faces: the rectangle src = {x0, y0, x1, y1} of a Golden TMX0 (RGBA32 or 8-bit) box-filtered into the rectangle dst of a dw x dh canvas, quantised to a PS2 8-bit TMX0
 * (255 colours + transparent). Returns 0 with a malloc'd file, -1 with a reason. */
int p4_golden_card_to_ps2(const uint8_t *tmx, size_t size, const int src[4], unsigned dw, unsigned dh, const int dst[4], uint8_t **out, size_t *out_size, char *reason, size_t capacity);
#endif
