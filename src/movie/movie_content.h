/* The movie picture's own black bars (public issue 44, video.movie_fit = crop).
 *
 * Many PS2 movies are coded 640x448 with their picture letterboxed inside it (the first and last ~40 rows are pure
 * black). The uploader measures those rows on each decoded frame (strict: every luma and chroma sample is black) and
 * applies a candidate only after it held for a few consecutive frames, so a dark scene cannot flicker the crop; a
 * row with any picture pixel (a burned-in subtitle, a logo) is not black, so its region is kept. */
#ifndef P4PC_MOVIE_MOVIE_CONTENT_H
#define P4PC_MOVIE_MOVIE_CONTENT_H

#include <stdint.h>

/* One decoded PS2 movie picture (the Y/Cb/Cr planes the uploader converts). `full_range` is 1 for JPEG range. */
void p4pc_movie_content_analyze(const uint8_t *y, const uint8_t *cb, const uint8_t *cr,
                                const int32_t stride[3], int32_t width, int32_t height, int full_range);
/* A new movie starts: forget the bars of the previous one. */
void p4pc_movie_content_reset(void);
/* The content rectangle of the current movie in normalized texture coordinates {left, top, right, bottom} (0..1).
 * Returns 1 when a letterbox was measured for a picture of this size, 0 for the whole picture. */
int p4pc_movie_content_uv(int32_t width, int32_t height, float rect[4]);

#endif
