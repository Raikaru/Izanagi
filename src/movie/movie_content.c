/* See movie_content.h: the movie picture's own black bars (video.movie_fit = crop). */
#include "movie_content.h"

#define MOVIE_CONTENT_HYSTERESIS 5 /* consecutive frames a new bar position must hold before it is applied */
#define MOVIE_CONTENT_TOLERANCE 2  /* rows of encoder ringing between two measurements of the same bar */

static struct {
    int32_t width, height;
    int top, bottom;       /* applied bars in picture rows */
    int pendingTop, pendingBottom, pendingFrames;
    int measured;          /* 1 once a picture of this size was seen */
} sContent;

void p4pc_movie_content_reset(void) {
    sContent.width = sContent.height = 0;
    sContent.top = sContent.bottom = 0;
    sContent.pendingTop = sContent.pendingBottom = sContent.pendingFrames = 0;
    sContent.measured = 0;
}

static int abs_int(int v) { return v < 0 ? -v : v; }

/* 1 when every sampled pixel of row `row` is black (limited-range black is luma 16; allow a little ringing, and require
 * neutral chroma so a very dark colour still counts as picture). */
static int movie_row_black(const uint8_t *y, const uint8_t *cb, const uint8_t *cr,
                           const int32_t stride[3], int32_t width, int32_t height, int32_t row, int full_range) {
    const int32_t lumaMax = full_range ? 8 : 24;
    const int32_t cw = (width + 1) / 2;
    const int32_t chRow = row / 2 > (height + 1) / 2 - 1 ? (height + 1) / 2 - 1 : row / 2;
    const uint8_t *yr = y + (size_t)row * stride[0];
    const uint8_t *cbr = cb + (size_t)chRow * stride[1];
    const uint8_t *crr = cr + (size_t)chRow * stride[2];

    for (int32_t x = 0; x < width; x += 2) {
        if (yr[x] > lumaMax) return 0;
    }
    for (int32_t x = 0; x < cw; x += 2) {
        const int32_t db = (int32_t)cbr[x] - 128, dr = (int32_t)crr[x] - 128;
        if (db > 8 || db < -8 || dr > 8 || dr < -8) return 0;
    }
    return 1;
}

/* 1 when the candidate content rows hold at least one clearly visible pixel: a nearly black frame (a fade, a black
 * screen) must not make its black rows look like letterbox bars. */
static int movie_content_lit(const uint8_t *y, int32_t stride, int32_t width, int32_t top, int32_t bottom, int full_range) {
    const int32_t lit = full_range ? 28 : 40;

    for (int32_t row = top; row < bottom; row += 2) {
        const uint8_t *yr = y + (size_t)row * stride;
        for (int32_t x = 0; x < width; x += 2) {
            if (yr[x] > lit) return 1;
        }
    }
    return 0;
}

void p4pc_movie_content_analyze(const uint8_t *y, const uint8_t *cb, const uint8_t *cr,
                                const int32_t stride[3], int32_t width, int32_t height, int full_range) {
    int32_t top = 0, bottom = 0;

    if (y == NULL || cb == NULL || cr == NULL || width <= 0 || height <= 0 || width > 8192 || height > 8192) return;
    if (width != sContent.width || height != sContent.height) {
        p4pc_movie_content_reset();
        sContent.width = width;
        sContent.height = height;
    }
    while (top < height && movie_row_black(y, cb, cr, stride, width, height, top, full_range)) top++;
    while (bottom < height - top && movie_row_black(y, cb, cr, stride, width, height, height - 1 - bottom, full_range)) bottom++;
    if (top + bottom > height - height / 3) return; /* less than a third of the picture left: not a letterbox */
    if (!movie_content_lit(y, stride[0], width, top, height - bottom, full_range)) return;
    sContent.measured = 1;

    if (abs_int(top - sContent.top) <= MOVIE_CONTENT_TOLERANCE &&
        abs_int(bottom - sContent.bottom) <= MOVIE_CONTENT_TOLERANCE) {
        sContent.pendingFrames = 0; /* the same bars as now, with the encoder's row of jitter */
        return;
    }
    if (sContent.pendingFrames > 0 &&
        abs_int(top - sContent.pendingTop) <= MOVIE_CONTENT_TOLERANCE &&
        abs_int(bottom - sContent.pendingBottom) <= MOVIE_CONTENT_TOLERANCE) {
        sContent.pendingFrames++;
    } else {
        sContent.pendingTop = top;
        sContent.pendingBottom = bottom;
        sContent.pendingFrames = 1;
    }
    if (sContent.pendingFrames >= MOVIE_CONTENT_HYSTERESIS) {
        sContent.top = sContent.pendingTop;
        sContent.bottom = sContent.pendingBottom;
        sContent.pendingFrames = 0;
    }
}

int p4pc_movie_content_uv(int32_t width, int32_t height, float rect[4]) {
    if (width <= 0 || height <= 0 || width != sContent.width || height != sContent.height || !sContent.measured) {
        rect[0] = 0.0f; rect[1] = 0.0f; rect[2] = 1.0f; rect[3] = 1.0f;
        return 0;
    }
    rect[0] = 0.0f;
    rect[1] = (float)sContent.top / (float)height;
    rect[2] = 1.0f;
    rect[3] = (float)(height - sContent.bottom) / (float)height;
    return 1;
}

