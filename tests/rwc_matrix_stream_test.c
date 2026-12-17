/* SPDX-License-Identifier: MIT */
/* RwMatrixStreamRead of the clean layer (src/rwclean/rwc_matrix_stream.c) against the recorded behaviour of Persona 3's function:
 * struct chunk, version window, 0x34 stored bytes, flags from the type word, orthonormalisation for type 3, the error codes. */
#include <stdio.h>
#include <string.h>
#include "rwclean/rwc.h"

RwMatrix *RwMatrixStreamRead(void *stream, RwMatrix *matrix);

typedef struct { int find_ok; unsigned length, version; unsigned char data[0x80]; unsigned avail; } Fake;
static int g_find_calls, g_create_calls, g_ortho_calls;
static unsigned g_find_type, g_err_plugin, g_err_code, g_errs;
static RwMatrix g_created;

RwBool RwStreamFindChunk(void *stream, RwUInt32 type, RwUInt32 *length, RwUInt32 *version)
{
    Fake *f = stream;
    g_find_calls++;
    g_find_type = type;
    *length = f->length;
    *version = f->version;
    return f->find_ok;
}
RwUInt32 RwStreamRead(void *stream, void *buffer, RwUInt32 length)
{
    Fake *f = stream;
    unsigned n = length < f->avail ? length : f->avail;
    memcpy(buffer, f->data, n);
    return n;
}
RwMatrix *RwMatrixCreate(void) { g_create_calls++; memset(&g_created, 0xA5, sizeof g_created); return &g_created; }
RwMatrix *RwMatrixOrthoNormalize(RwMatrix *dst, const RwMatrix *src) { g_ortho_calls++; dst->pos.x = 1234.0f; (void)src; return dst; }
void rwcReportError(RwInt32 plugin, RwInt32 code) { g_err_plugin = (unsigned)plugin; g_err_code = (unsigned)code; g_errs++; }

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static void reset(void) { g_find_calls = g_create_calls = g_ortho_calls = 0; g_errs = 0; g_err_code = 0; }

static Fake sample(unsigned type)
{
    Fake f;
    float v[12];
    unsigned i;

    memset(&f, 0, sizeof f);
    f.find_ok = 1;
    f.length = 0x34;
    f.version = 0x37002;
    f.avail = 0x34;
    for (i = 0; i < 12; i++) v[i] = (float)(i + 1);
    memcpy(f.data, v, 48);
    memcpy(f.data + 48, &type, 4);
    return f;
}

int main(void)
{
    RwMatrix m;
    RwMatrix *r;
    Fake f;

    /* the stored values land in the rows; flags are the type word & 3; a given matrix is filled in place */
    memset(&m, 0xCC, sizeof m);
    f = sample(0x2);
    reset();
    r = RwMatrixStreamRead(&f, &m);
    CHECK(r == &m && g_find_type == 1 && g_create_calls == 0 && g_ortho_calls == 0 && g_errs == 0);
    CHECK(m.right.x == 1 && m.right.z == 3 && m.up.x == 4 && m.at.y == 8 && m.pos.z == 12 && m.flags == 2);
    CHECK(m.pad1 == 0xCCCCCCCCu && m.pad3 == 0xCCCCCCCCu);          /* the padding words are not written */

    /* no matrix given: one is created; an upper type bit is dropped */
    f = sample(0x30001);
    reset();
    r = RwMatrixStreamRead(&f, 0);
    CHECK(r == &g_created && g_create_calls == 1 && g_created.flags == 1 && g_created.pos.y == 11);

    /* type 3 is orthonormalised after the copy */
    f = sample(3);
    reset();
    r = RwMatrixStreamRead(&f, &m);
    CHECK(r == &m && g_ortho_calls == 1 && m.pos.x == 1234.0f && m.flags == 3);

    /* version window [0x35000, 0x37003) */
    f = sample(0); f.version = 0x34fff; reset();
    CHECK(RwMatrixStreamRead(&f, &m) == 0 && g_err_code == 0x80000004u && g_err_plugin == 1);
    f.version = 0x35000; reset(); CHECK(RwMatrixStreamRead(&f, &m) == &m && g_errs == 0);
    f.version = 0x37002; reset(); CHECK(RwMatrixStreamRead(&f, &m) == &m && g_errs == 0);
    f.version = 0x37003; reset(); CHECK(RwMatrixStreamRead(&f, &m) == 0 && g_err_code == 0x80000004u);

    /* a chunk that cannot be found, one that reads short, one that is longer than a stored matrix */
    f = sample(0); f.find_ok = 0; reset();
    CHECK(RwMatrixStreamRead(&f, &m) == 0 && g_err_code == 0x8000001Au && g_create_calls == 0);
    f = sample(0); f.avail = 0x20; reset();
    CHECK(RwMatrixStreamRead(&f, 0) == 0 && g_err_code == 0x8000001Au && g_create_calls == 0);
    f = sample(0); f.length = 0x40; f.avail = 0x40; reset();
    CHECK(RwMatrixStreamRead(&f, &m) == 0 && g_err_code == 0x8000001Au);

    /* a shorter chunk leaves the rest of the stored matrix zero */
    f = sample(3); f.length = f.avail = 0x30; reset();
    memset(&m, 0xCC, sizeof m);
    CHECK(RwMatrixStreamRead(&f, &m) == &m && m.flags == 0 && g_ortho_calls == 0);

    if (!fails) puts("rwc_matrix_stream: ok");
    return fails != 0;
}
