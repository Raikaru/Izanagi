/* SPDX-License-Identifier: MIT */
/* Izanagi RenderWare clean layer: textures and texture dictionaries (docs/rw_clean.md, core-texture).
 *
 * A texture names a raster (and, for a masked texture, the name of its mask). Textures live in free-list blocks of the texture module and may sit in one texture dictionary at
 * a time (a dictionary is a list of textures, itself on the module's list of dictionaries). The module keeps a "current" dictionary that a texture read puts its textures in and
 * looks them up in, and the callbacks that find, read and build mipmaps for textures (the application may replace them). */
#define RWC_CORE 1
#include "rwc_frame.h"
#include <stddef.h>

typedef struct RwcPluginRegistry RwcPluginRegistry;
struct RwcPluginRegistry {
    RwInt32 sizeOfStruct;
    RwInt32 origSizeOfStruct;
    RwInt32 maxSizeOfStruct;
    RwInt32 staticAlloc;
    void *firstEntry;
    void *lastEntry;
};

typedef struct RwcTexture RwcTexture;
typedef struct RwcTexDict RwcTexDict;
struct RwcTexture {
    void *raster;
    RwcTexDict *dict;
    RwcLink inDict;
    char name[32];
    char mask[32];
    RwUInt32 filterAddressing;
    RwInt32 refCount;
};

struct RwcTexDict {
    RwcObject object;
    RwcLink textures;
    RwcLink inList;
};

_Static_assert(sizeof(RwcTexture) == 0x58, "a texture is 0x58 bytes");
_Static_assert(__builtin_offsetof(RwcTexture, name) == 0x10, "a texture's name is at 0x10");
_Static_assert(__builtin_offsetof(RwcTexture, mask) == 0x30, "a texture's mask name is at 0x30");
_Static_assert(__builtin_offsetof(RwcTexture, refCount) == 0x54, "a texture's reference count is at 0x54");
_Static_assert(sizeof(RwcTexDict) == 0x18, "a texture dictionary is 0x18 bytes");

typedef RwcTexture *(*RwcTexFindFn)(const char *name, const char *mask);
typedef RwcTexture *(*RwcTexReadFn)(const char *name, const char *mask);
typedef RwInt32 (*RwcTexMipmapFn)(void *raster, void *image);
typedef RwInt32 (*RwcTexMipNameFn)(char *name, char *mask, RwInt32 level, RwInt32 format);

typedef struct RwcTexGlobals {
    RwcLink dicts;               /* the dictionaries */
    void *texFreeList;
    void *dictFreeList;
    RwcTexDict *current;
    RwcTexReadFn readCB;
    RwcTexFindFn findCB;
    RwInt32 mipmapping;
    RwInt32 autoMipmapping;
    RwInt32 reserved;
    RwUInt16 reserved16;
    RwcTexMipmapFn buildMipmapsCB;
    RwcTexMipNameFn mipmapNameCB;
} RwcTexGlobals;

#define RWC_TEX_GLOBALS RWC_MODULE_GLOBALS(RwcTexGlobals, RWC_TEX_MODULE)
#define RWC_TEX_REGISTRY ((RwcPluginRegistry *)RWC_TEX_REGISTRY_ADDR)
#define RWC_TEXDICT_REGISTRY ((RwcPluginRegistry *)RWC_TEXDICT_REGISTRY_ADDR)
#define RWC_TEX_TYPE_DICT 6
#define RWC_TEX_LIST_HINT 0x00040006u
#define RWC_TEX_ENTRY_HINT 0x00030006u
#define RWC_TEXDICT_LIST_HINT 0x00040408u
#define RWC_TEXDICT_ENTRY_HINT 0x00030016u
#define RWC_TEX_NAME 32
#define RWC_TEX_FILTER_DEFAULT 0x1101u
#define RWC_TEX_ERR_NAME 0x8000001e
#define RWC_TEX_ERR_READ 0x16

void *RwFreeListCreateAndPreallocateSpace(RwInt32 entrySize, RwInt32 entriesPerBlock, RwInt32 alignment, RwInt32 numBlocksToPreallocate,
                                          void *inPlaceSpaceForFreeListStruct, RwUInt32 hint);
RwBool RwFreeListDestroy(void *freeList);
RwcPluginRegistry *_rwPluginRegistryInitObject(RwcPluginRegistry *reg, void *object);
RwcPluginRegistry *_rwPluginRegistryDeInitObject(RwcPluginRegistry *reg, void *object);
typedef void *(*RwcPluginFn)();      /* a plugin's callback, passed through as it comes */
RwInt32 _rwPluginRegistryAddPlugin(RwcPluginRegistry *reg, RwInt32 size, RwUInt32 pluginID, RwcPluginFn constructCB, RwcPluginFn destructCB, RwcPluginFn copyCB);
RwInt32 RwRasterDestroy(void *raster);
size_t strlen(const char *s);
char *strncpy(char *dst, const char *src, size_t n);
RwcTexture *TextureDefaultNormalRead(const char *name, const char *mask);
RwcTexture *TextureDefaultMipmapRead(const char *name, const char *mask);
void *TextureRasterDefaultBuildMipmaps(void *raster, void *image);

RwcTexture *RwTexDictionaryFindNamedTexture(RwcTexDict *dict, const char *name);
RwcTexture *RwTexDictionaryAddTexture(RwcTexDict *dict, RwcTexture *texture);
RwcTexture *RwTexDictionaryRemoveTexture(RwcTexture *texture);
RwcTexDict *RwTexDictionaryCreate(void);
RwInt32 RwTextureDestroy(RwcTexture *texture);
RwcTexDict *RwTexDictionaryForAllTextures(RwcTexDict *dict, RwInt32 (*fn)(RwcTexture *, void *), void *data);

static void rwcTexLinkInit(RwcLink *l)
{
    l->next = l;
    l->prev = l;
}

static void rwcTexLinkAddHead(RwcLink *head, RwcLink *l)
{
    l->next = head->next;
    l->prev = head;
    head->next->prev = l;
    head->next = l;
}

static void rwcTexLinkRemove(RwcLink *l)
{
    l->prev->next = l->next;
    l->next->prev = l->prev;
}

#define RWC_TEX_FROM_LINK(l) ((RwcTexture *)((char *)(l) - __builtin_offsetof(RwcTexture, inDict)))
#define RWC_TEXDICT_FROM_LINK(l) ((RwcTexDict *)((char *)(l) - __builtin_offsetof(RwcTexDict, inList)))

/* The dictionary of the module's open and of RwTexDictionaryCreate: from the dictionary free list, a type, no owner, an empty list of textures, on the head of the module's list. */
static RwcTexDict *rwcTexDictNew(void)
{
    RwcTexGlobals *g = RWC_TEX_GLOBALS;
    RwcTexDict *dict = (RwcTexDict *)RWC_ALLOC_FREELIST_ALLOC(g->dictFreeList, RWC_TEXDICT_ENTRY_HINT);

    if (!dict)
        return 0;
    *(RwUInt32 *)&dict->object = RWC_TEX_TYPE_DICT;
    dict->object.parent = 0;
    rwcTexLinkInit(&dict->textures);
    rwcTexLinkAddHead(&g->dicts, &dict->inList);
    _rwPluginRegistryInitObject(RWC_TEXDICT_REGISTRY, dict);
    return dict;
}

// FUN_003EF0D0
RwcTexDict *RwTexDictionaryCreate(void)
{
    return rwcTexDictNew();
}

static RwInt32 rwcTexDestroyEach(RwcTexture *tex, void *data)
{
    (void)data;
    return RwTextureDestroy(tex);
}

/* A dictionary goes: its textures lose their place (each is destroyed once: a texture that is held elsewhere stays alive but out of the dictionary), the plugins
 * tear it down, it leaves the module's list (and the current-dictionary word, if it was that) and its entry returns to the free list. */
static void rwcTexDictFree(RwcTexDict *dict)
{
    RwcTexGlobals *g = RWC_TEX_GLOBALS;

    RwTexDictionaryForAllTextures(dict, rwcTexDestroyEach, 0);
    _rwPluginRegistryDeInitObject(RWC_TEXDICT_REGISTRY, dict);
    rwcTexLinkRemove(&dict->inList);
    if (g->current == dict)
        g->current = 0;
    ((RwcFreeListFreeFn)RWC_ALLOC_FREELIST_FREE)(g->dictFreeList, dict);
}

// FUN_003EF1B0
RwInt32 RwTexDictionaryDestroy(RwcTexDict *dict)
{
    rwcTexDictFree(dict);
    return 1;
}

/* fn(texture, data) for each texture of the dictionary (the next one is taken before the call: the callback may destroy its texture), stopping at the first 0. */
// FUN_003EF260
RwcTexDict *RwTexDictionaryForAllTextures(RwcTexDict *dict, RwInt32 (*fn)(RwcTexture *, void *), void *data)
{
    RwcLink *l = dict->textures.next;

    while (l != &dict->textures) {
        RwcLink *next = l->next;

        if (!fn(RWC_TEX_FROM_LINK(l), data))
            break;
        l = next;
    }
    return dict;
}

// FUN_003EF2E0
RwcTexture *RwTextureCreate(void *raster)
{
    RwcTexGlobals *g = RWC_TEX_GLOBALS;
    RwcTexture *tex = (RwcTexture *)RWC_ALLOC_FREELIST_ALLOC(g->texFreeList, RWC_TEX_ENTRY_HINT);

    if (!tex)
        return 0;
    tex->raster = raster;
    tex->dict = 0;
    tex->name[0] = 0;
    tex->mask[0] = 0;
    tex->filterAddressing = RWC_TEX_FILTER_DEFAULT;
    tex->refCount = 1;
    _rwPluginRegistryInitObject(RWC_TEX_REGISTRY, tex);
    return tex;
}

/* One reference less; the last one takes the texture apart: its plugins, its raster, its place in its dictionary, its entry. */
// FUN_003EF3A0
RwInt32 RwTextureDestroy(RwcTexture *tex)
{
    RwcTexGlobals *g = RWC_TEX_GLOBALS;

    tex->refCount--;
    if (tex->refCount <= 0) {
        _rwPluginRegistryDeInitObject(RWC_TEX_REGISTRY, tex);
        if (tex->raster)
            RwRasterDestroy(tex->raster);
        if (tex->dict)
            rwcTexLinkRemove(&tex->inDict);
        ((RwcFreeListFreeFn)RWC_ALLOC_FREELIST_FREE)(g->texFreeList, tex);
    }
    return 1;
}

/* The name as the texture keeps it: 31 characters at most (a longer one is reported, and cut). */
static RwcTexture *rwcTexSetString(RwcTexture *tex, char *field, const char *name)
{
    strncpy(field, name, RWC_TEX_NAME);
    if (strlen(name) >= RWC_TEX_NAME) {
        rwcReportError(1, (RwInt32)RWC_TEX_ERR_NAME);
        field[RWC_TEX_NAME - 1] = 0;
    }
    return tex;
}

// FUN_003EF470
RwcTexture *RwTextureSetName(RwcTexture *tex, const char *name)
{
    return rwcTexSetString(tex, tex->name, name);
}

// FUN_003EF510
RwcTexture *RwTextureSetMaskName(RwcTexture *tex, const char *name)
{
    return rwcTexSetString(tex, tex->mask, name);
}

// FUN_003EF080
RwcTexture *RwTextureSetRaster(RwcTexture *tex, void *raster)
{
    tex->raster = raster;
    if (raster)
        RWC_TEX_RASTER_ENTRY(tex, raster, 0);
    return tex;
}

/* A texture in a dictionary: out of the dictionary it was in, then at the head of this one. */
// FUN_003EF5B0
RwcTexture *RwTexDictionaryAddTexture(RwcTexDict *dict, RwcTexture *tex)
{
    if (tex->dict)
        RwTexDictionaryRemoveTexture(tex);
    tex->dict = dict;
    rwcTexLinkAddHead(&dict->textures, &tex->inDict);
    return tex;
}

// FUN_003EF610
RwcTexture *RwTexDictionaryRemoveTexture(RwcTexture *tex)
{
    if (tex->dict) {
        rwcTexLinkRemove(&tex->inDict);
        tex->dict = 0;
    }
    return tex;
}

/* Whether two names are the same, A to Z and a to z being one letter (nothing else is folded). */
// FUN_003EEE70
RwInt32 StringCompare(const char *a, const char *b)
{
    for (;;) {
        RwUInt8 ca = (RwUInt8)*a++, cb = (RwUInt8)*b++;

        if (ca >= 'A' && ca <= 'Z')
            ca = (RwUInt8)(ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z')
            cb = (RwUInt8)(cb + ('a' - 'A'));
        if (ca != cb)
            return 0;
        if (!ca)
            return 1;
    }
}

// FUN_003EF650
RwcTexture *RwTexDictionaryFindNamedTexture(RwcTexDict *dict, const char *name)
{
    RwcLink *l;

    for (l = dict->textures.next; l != &dict->textures; l = l->next) {
        RwcTexture *tex = RWC_TEX_FROM_LINK(l);

        if (StringCompare(tex->name, name))
            return tex;
    }
    return 0;
}

/* The default find: in the current dictionary, or, with none, in each dictionary of the module in turn. */
// FUN_003EEF60
RwcTexture *TextureDefaultFind(const char *name, const char *mask)
{
    RwcTexGlobals *g = RWC_TEX_GLOBALS;

    (void)mask;
    if (g->current)
        return RwTexDictionaryFindNamedTexture(g->current, name);
    {
        RwcLink *l;

        for (l = g->dicts.next; l != &g->dicts; l = l->next) {
            RwcTexture *tex = RwTexDictionaryFindNamedTexture(RWC_TEXDICT_FROM_LINK(l), name);

            if (tex)
                return tex;
        }
    }
    return 0;
}

// FUN_003EF6B0
RwcTexDict *RwTexDictionarySetCurrent(RwcTexDict *dict)
{
    RWC_TEX_GLOBALS->current = dict;
    return dict;
}

// FUN_003EF6D0
RwcTexDict *RwTexDictionaryGetCurrent(void)
{
    return RWC_TEX_GLOBALS->current;
}

// FUN_003EF000
RwInt32 RwTextureSetMipmapping(RwInt32 flag)
{
    RWC_TEX_GLOBALS->mipmapping = flag;
    return 1;
}

// FUN_003EF020
RwInt32 rwcTextureGetMipmapping(void)
{
    return RWC_TEX_GLOBALS->mipmapping;
}

// FUN_003EF040
RwInt32 RwTextureSetAutoMipmapping(RwInt32 flag)
{
    RWC_TEX_GLOBALS->autoMipmapping = flag;
    return 1;
}

// FUN_003EF060
RwInt32 rwcTextureGetAutoMipmapping(void)
{
    return RWC_TEX_GLOBALS->autoMipmapping;
}

/* The default mipmap naming: level 1 to 15 appends "m" and the level as a lower-case hexadecimal digit to the name and to the mask name (when there is one). */
static void rwcTexAppendLevel(char *s, RwInt32 level)
{
    s += strlen(s);
    s[0] = 'm';
    s[1] = "0123456789abcdef"[level];
    s[2] = 0;
}

// FUN_003EDA60
RwInt32 TextureDefaultMipmapName(char *name, char *mask, RwInt32 level, RwInt32 format)
{
    (void)format;
    if (level >= 1 && level <= 15) {
        rwcTexAppendLevel(name, level);
        if (mask && mask[0])
            rwcTexAppendLevel(mask, level);
    }
    return 1;
}

// FUN_003EF6F0
RwInt32 RwTextureGenerateMipmapName(char *name, char *mask, RwInt32 level, RwInt32 format)
{
    return RWC_TEX_GLOBALS->mipmapNameCB(name, mask, level, format);
}

// FUN_003EF8C0
RwInt32 RwTextureRasterGenerateMipmaps(void *raster, void *image)
{
    return RWC_TEX_GLOBALS->buildMipmapsCB(raster, image);
}

/* The default read: the texture's image from files by name, with its mipmap levels if the module's mipmapping flag is set. */
// FUN_003EEA90
RwcTexture *TextureDefaultRead(const char *name, const char *mask)
{
    if (RWC_TEX_GLOBALS->mipmapping)
        return TextureDefaultMipmapRead(name, mask);
    return TextureDefaultNormalRead(name, mask);
}

// FUN_003EF740
RwcTexture *RwTextureRead(const char *name, const char *mask)
{
    RwcTexGlobals *g = RWC_TEX_GLOBALS;
    RwcTexture *tex = g->findCB(name, mask);

    if (tex) {
        tex->refCount++;
        return tex;
    }
    tex = g->readCB(name, mask);
    if (!tex) {      /* the read failed: reported with the names (error 0x16, for the core) */
        RwError e;

        e.pluginID = 1;
        e.errorCode = _rwerror(RWC_TEX_ERR_READ, name, mask ? mask : "");
        RwErrorSet(&e);
        return 0;
    }
    if (g->current)
        RwTexDictionaryAddTexture(g->current, tex);
    return tex;
}

// FUN_003EF890
RwInt32 RwTextureRegisterPlugin(RwInt32 size, RwUInt32 pluginID, void *constructCB, void *destructCB, void *copyCB)
{
    return _rwPluginRegistryAddPlugin(RWC_TEX_REGISTRY, size, pluginID, (RwcPluginFn)constructCB, (RwcPluginFn)destructCB, (RwcPluginFn)copyCB);
}

/* The module's start-up: the free lists (a texture's and a dictionary's), the empty list of dictionaries, the default callbacks and flags and the default dictionary, which is the current one. */
// FUN_003EFAC0
void *_rwTextureOpen(void *instance, RwInt32 offset, RwInt32 size)
{
    RwcTexGlobals *g;
    RwcTexDict *dict;

    (void)size;
    RWC_TEX_MODULE.globalsOffset = offset;
    g = RWC_TEX_GLOBALS;
    g->texFreeList = RwFreeListCreateAndPreallocateSpace(sizeof(RwcTexture), 0x80, 4, 1, RWC_TEX_LIST_DESC, RWC_TEX_LIST_HINT);
    if (!g->texFreeList)
        return 0;
    g->dictFreeList = RwFreeListCreateAndPreallocateSpace(sizeof(RwcTexDict), 5, 4, 1, RWC_TEXDICT_LIST_DESC, RWC_TEXDICT_LIST_HINT);
    if (!g->dictFreeList)
        return 0;
    rwcTexLinkInit(&g->dicts);
    g->readCB = TextureDefaultRead;
    g->findCB = TextureDefaultFind;
    g->mipmapping = 0;
    g->autoMipmapping = 0;
    g->reserved = 0;
    g->reserved16 = 0;
    g->buildMipmapsCB = (RwcTexMipmapFn)TextureRasterDefaultBuildMipmaps;
    g->mipmapNameCB = TextureDefaultMipmapName;
    dict = rwcTexDictNew();
    if (!dict)
        return 0;
    g->current = dict;
    RWC_TEX_DEFAULT_DICT = dict;
    RWC_TEX_MODULE.numInstances++;
    return instance;
}

// FUN_003EF900
void *_rwTextureClose(void *instance, RwInt32 offset, RwInt32 size)
{
    RwcTexGlobals *g = RWC_TEX_GLOBALS;

    (void)offset;
    (void)size;
    rwcTexDictFree(RWC_TEX_DEFAULT_DICT);
    RwFreeListDestroy(g->texFreeList);
    RwFreeListDestroy(g->dictFreeList);
    g->texFreeList = 0;
    g->dictFreeList = 0;
    g->current = 0;
    RWC_TEX_DEFAULT_DICT = 0;
    RWC_TEX_MODULE.numInstances--;
    return instance;
}
