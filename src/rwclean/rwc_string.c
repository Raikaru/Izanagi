/* SPDX-License-Identifier: MIT */
/* Izanagi RenderWare clean layer: the engine's string functions (docs/rw_clean.md, plcore-string).
 *
 * The engine keeps a table of string and formatting functions (the C library's, plus four of its own: case-insensitive comparison,
 * upper and lower case, and character search); the engine's start-up fills it. A string in a stream is a chunk (type 2) whose data is the
 * string with its terminator, rounded up to a multiple of four bytes. */
#define RWC_PLCORE 1
#include "rwc.h"
#include <stddef.h>

/* The retail C library entries the table holds (include/p4pc/libc_rename.h binds the names). */
int sprintf(char *buffer, const char *format, ...);
int vsprintf(char *buffer, const char *format, void *args);
char *strcpy(char *dst, const char *src);
char *strncpy(char *dst, const char *src, size_t count);
char *strcat(char *dst, const char *src);
char *strncat(char *dst, const char *src, size_t count);
char *strstr(const char *haystack, const char *needle);
int strcmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, size_t count);
size_t strlen(const char *s);
char *strtok(char *s, const char *delimiters);
int sscanf(const char *s, const char *format, ...);

RwBool RwStreamReadChunkHeader(void *stream, RwUInt32 *type, RwUInt32 *length, RwUInt32 *version, RwUInt32 *build);
void *RwStreamSkip(void *stream, RwUInt32 length);
RwUInt32 RwStreamRead(void *stream, void *buffer, RwUInt32 length);
void *RwStreamWrite(void *stream, const void *buffer, RwUInt32 length);
void *_rwStreamWriteVersionedChunkHeader(void *stream, RwUInt32 type, RwUInt32 size, RwUInt32 version, RwUInt32 build);

#define RWC_ID_STRING 2
#define RWC_ID_UNICODESTRING 0x13
#define RWC_ERR_BADVERSION 0x80000004
#define RWC_STRING_VERSION 0x37002u
#define RWC_STRING_BUILD 0x37u

/* Characters are signed, and only the letters of ASCII change case. */
static signed char rwcLower(signed char c)
{
    return (c >= 'A' && c <= 'Z') ? (signed char)(c + 32) : c;
}

static signed char rwcUpper(signed char c)
{
    return (c >= 'a' && c <= 'z') ? (signed char)(c - 32) : c;
}

// FUN_003E47C0
RwInt32 StrICmp(const char *a, const char *b)
{
    for (;; a++, b++) {
        signed char ca = rwcLower((signed char)*a), cb = rwcLower((signed char)*b);

        if (ca != cb)
            return (RwInt32)ca - (RwInt32)cb;
        if (ca == 0)
            return 0;
    }
}

// FUN_003E4880
char *StrUpr(char *s)
{
    char *p;

    for (p = s; *p; p++)
        *p = (char)rwcUpper((signed char)*p);
    return s;
}

// FUN_003E48D0
char *StrLwr(char *s)
{
    char *p;

    for (p = s; *p; p++)
        *p = (char)rwcLower((signed char)*p);
    return s;
}

/* The first occurrence of the character (the terminator is found too); the character is taken as a byte. */
// FUN_003E4920
char *StrChr(const char *s, RwInt32 c)
{
    for (;; s++) {
        if (*s == (char)c)
            return (char *)s;
        if (*s == 0)
            return 0;
    }
}

// FUN_003E4960
char *StrRChr(const char *s, RwInt32 c)
{
    const char *last = 0;

    for (;; s++) {
        if (*s == (char)c)
            last = s;
        if (*s == 0)
            return (char *)last;
    }
}

/* The table of string functions (RWC_STRING_FUNCS): sprintf, vsprintf, strcpy, strncpy, strcat, strncat, the engine's own reverse search and search, strstr, strcmp, strncmp, the
 * engine's own case-insensitive comparison, strlen, the engine's own upper and lower case, strtok and sscanf. */
typedef struct RwcStringFuncs {
    int (*printfFn)(char *, const char *, ...);
    int (*vprintfFn)(char *, const char *, void *);
    char *(*copyFn)(char *, const char *);
    char *(*copyNFn)(char *, const char *, size_t);
    char *(*catFn)(char *, const char *);
    char *(*catNFn)(char *, const char *, size_t);
    char *(*rchrFn)(const char *, RwInt32);
    char *(*chrFn)(const char *, RwInt32);
    char *(*strFn)(const char *, const char *);
    int (*cmpFn)(const char *, const char *);
    int (*cmpNFn)(const char *, const char *, size_t);
    RwInt32 (*icmpFn)(const char *, const char *);
    size_t (*lenFn)(const char *);
    char *(*uprFn)(char *);
    char *(*lwrFn)(char *);
    char *(*tokFn)(char *, const char *);
    int (*scanfFn)(const char *, const char *, ...);
} RwcStringFuncs;

_Static_assert(sizeof(RwcStringFuncs) == 17 * 4, "the string function table is 17 words");

/* The engine's start-up fills the table (17 words at 0x008873A4). The program's strcpy and strcat (0x00442830, 0x00442428) have no implementation in the port (crt_guard): the
 * table gets the port's own adapters for those two, so those two words differ from the retail run's; every other word is the program's address. */
// FUN_003E49A0
RwBool _rwStringOpen(void)
{
    RwcStringFuncs *t = &RWC_STRING_FUNCS;

    t->printfFn = sprintf;
    t->vprintfFn = vsprintf;
    t->copyFn = strcpy;
    t->copyNFn = strncpy;
    t->catFn = strcat;
    t->catNFn = strncat;
    t->rchrFn = StrRChr;
    t->chrFn = StrChr;
    t->strFn = strstr;
    t->cmpFn = strcmp;
    t->cmpNFn = strncmp;
    t->icmpFn = StrICmp;
    t->lenFn = strlen;
    t->uprFn = StrUpr;
    t->lwrFn = StrLwr;
    t->tokFn = strtok;
    t->scanfFn = sscanf;
    return RWC_TRUE;
}

/* The size of a string's chunk data: its length and terminator, up to a multiple of four. */
// FUN_003E4AD0
RwInt32 _rwStringStreamGetSize(const char *string)
{
    return (RwInt32)((strlen(string) + 4u) & ~3u);
}

/* The chunk header, then that many bytes straight from the string's address (whatever follows the terminator in memory pads the data). */
// FUN_003E4B20
const char *_rwStringStreamWrite(const char *string, void *stream)
{
    RwUInt32 size = (RwUInt32)_rwStringStreamGetSize(string);

    if (!_rwStreamWriteVersionedChunkHeader(stream, RWC_ID_STRING, size, RWC_STRING_VERSION, RWC_STRING_BUILD))
        return 0;
    if (!RwStreamWrite(stream, string, size))
        return 0;
    return string;
}

/* A string chunk's data read through a block of 0x40 bytes (wide: 0x80): narrow characters go to the string as they are, wide ones (two bytes each) keep their low byte. A block the stream cannot give
 * ends the read with NULL; what earlier blocks put in the string stays. */
#define RWC_STRING_BLOCK 0x40
#define RWC_STRING_WIDE_BLOCK 0x80      /* (the wide read takes 0x80 bytes, 64 characters, at once) */

static void rwcStringCopy(char *dst, const volatile char *src, RwInt32 n)
{
    RwInt32 i;
    volatile char *d = (volatile char *)dst;

    for (i = 0; i < n; i++)
        d[i] = src[i];      /* (volatile: a loop of this kind would otherwise become a call of memcpy, which the program's code does not make here) */
}

// FUN_003E4BE0
char *rwStringStreamReadNarrow(char *string, void *stream, RwInt32 size)
{
    char block[RWC_STRING_BLOCK];
    RwInt32 done = 0;

    while (size > 0) {
        RwInt32 n = size < RWC_STRING_BLOCK ? size : RWC_STRING_BLOCK;

        if (RwStreamRead(stream, block, (RwUInt32)n) != (RwUInt32)n)
            return 0;
        rwcStringCopy(string + done, block, n);
        done += n;
        size -= n;
    }
    return string;
}

// FUN_003E4D80
char *rwStringStreamReadWide(char *string, void *stream, RwInt32 size)
{
    char block[RWC_STRING_WIDE_BLOCK];
    RwInt32 done = 0;

    while (size > 0) {
        RwInt32 n = size < RWC_STRING_WIDE_BLOCK ? size : RWC_STRING_WIDE_BLOCK, i;

        if (RwStreamRead(stream, block, (RwUInt32)n) != (RwUInt32)n)
            return 0;
        for (i = 0; i < n / 2; i++)
            string[done + i] = block[2 * i];
        done += n / 2;
        size -= n;
    }
    return string;
}

/* The next string chunk of the stream, narrow (type 2) or wide (type 0x13): every header is checked for a library version in [0x35000, 0x37003) (error 0x80000004, NULL), other chunks are skipped. */
// FUN_003E4F60
char *_rwStringStreamFindAndRead(char *string, void *stream)
{
    RwUInt32 type, length, version;

    for (;;) {
        if (!RwStreamReadChunkHeader(stream, &type, &length, &version, 0))
            return 0;
        if (version < 0x35000u || version > 0x37002u) {
            rwcReportError(1, (RwInt32)RWC_ERR_BADVERSION);
            return 0;
        }
        if (type == RWC_ID_STRING)
            return rwStringStreamReadNarrow(string, stream, (RwInt32)length);
        if (type == RWC_ID_UNICODESTRING)
            return rwStringStreamReadWide(string, stream, (RwInt32)length);
        if (!RwStreamSkip(stream, length))
            return 0;
    }
}
