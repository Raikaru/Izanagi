/* Native Golden source admission at the existing model manager's load/cache seams.
 * The guest registry still owns Model allocation, buckets, draw queue and destruction.
 * Host records own pending publication and native AMD resources, never guest pointers. */
#include "p4pc/golden_model_game.h"
#include "p4pc/golden_model.h"
#include "p4pc/golden_resources.h"
#include "p4pc/game_mode.h"
#include "p4pc/golden_lmap.h"
#include "p4pc/golden_lmap_page.h"
#include "p4pc/game_table_admission_native.h"
#include "p4pc/frame_alarm_seam.h"
#include "p4pc/platform.h"
#include "p4pc/guest.h"
#include "../files/vfs.h"
#include "golden_field_objects.h"
#include "golden_model_rw.h"
#include "p4pc/gmem.h"
#include "p4pc/dt.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "golden_enemy_se.h"

#define MODEL_CLUMP 0xdc
#define MODEL_AUX 0x30c
#define MODEL_TYPE 0xd4
#define MODEL_ID 0xd6

typedef struct GameModel {
    struct GameModel *next;
    void *model, *clump;
    int32_t alarm;
    int deferred;   /* the frame-boundary alarm table (16 slots) was full when the model was created: the alarm is taken by a later poll */
    int published;
    int inert;      /* title character/shadow model: no node/motion producer yet (labelled stage-A deviation) */
    int door;       /* a field object from a P3FieldPos ..._door (1) or ..._door_atari (2) bone: stands for the PS2's per4DungeonDoor / per4DungeonDoorCollis clump user data */
    int hold_pose;  /* real Golden title character: frame 0 of Golden's one motion is held until the PS2 title asks for its reaction clip (animation id 2) */
    int32_t clip_alarm;     /* the reaction clip's time driver (a repeating 1/60 s alarm), 0 when idle */
    double clip_seconds;    /* elapsed clip time: one tick per alarm, so the clip is deterministic in lockstep runs */
    int mot_active;         /* in-game motion route (stage A): a request on layer 0 selected the Golden clip `mot_ordinal` of this model */
    int mot_loop;           /* flags bit 0 of the request */
    int mot_bad;            /* the clip could not be posed (absent / unresolved channels): the pose stays where it is, no retry every frame */
    uint32_t mot_ordinal;   /* physical clip ordinal in file order (0 = the base clip) */
    int mot_animation;      /* the PS2 animation index that was asked (for the log) */
    double mot_seconds;     /* elapsed clip time in seconds: the sum of clock unit * layer speed * p4_dt / 30 since the request */
} GameModel;
static GameModel *models;

int p4_golden_game_models_active(void) { return p4_game_mode() == P4_GAME_MODE_GOLDEN; }
static int fail(char *error, size_t capacity, const char *reason)
{
    if (error && capacity) snprintf(error, capacity, "%s", reason);
    return -1;
}
int p4_golden_game_model_name(uint32_t type, uint16_t id,
    const P4GoldenModelSelectors *s, const uint8_t *definition, size_t size,
    int packed, char *out, size_t capacity, char *error, size_t error_capacity)
{
    char name[256]; int n = -1;
    type &= 0xffffu;
    switch (type) {
    case 1:
        if (!s || !s->character_ready)
            return fail(error,error_capacity,"pending:M11m-costume-calendar-state");
        if (id == 1 && s->hero_special)
            n = snprintf(name,sizeof name,"model/player/bc%03X_cff.AMD",(unsigned)id);
        else if (s->costume)
            n = snprintf(name,sizeof name,"model/player/bc%03X_c%x.AMD",(unsigned)id,(unsigned)s->costume);
        else n = snprintf(name,sizeof name,"model/player/bc%03X.AMD",(unsigned)id);
        break;
    case 2: n = snprintf(name,sizeof name,"model/enemy/em%03X.AMD",(unsigned)id); break;
    case 3:
    case 11: n = snprintf(name,sizeof name,"model/persona/ps%03X.AMD",(unsigned)id); break;     /* PS2 type 11 (facilityp) = the combine effect's persona model */
    case 4:
    case 9: n = snprintf(name,sizeof name,"model/field/fc_%02u_%02u.AMD",id >> 8,id & 255u); break;     /* PS2 type 9 = %sfield/fc_%02d_%02d (btlBossResolveModelName) */
    case 7:
    case 10: n = snprintf(name,sizeof name,"model/weapon/wp%03X.AMD",(unsigned)id); break;           /* PS2: %sweapon/wp%03X (the costume form _c1 is the PS2's winter model: not selected) */
    case 8: n = snprintf(name,sizeof name,"model/symbol/es%03X.AMD",(unsigned)id); break;           /* PS2: %ssymbol/es%03X */
    case 5: {
        uint32_t variant;
        if (!definition) return fail(error,error_capacity,"pending:U12-npc-definition-source");
        P4GoldenNpcSelectors npc = {0};
        if (s) npc = (P4GoldenNpcSelectors){s->npc_f0,s->npc_f1,s->npc_context,
            s->npc_has_f0,s->npc_has_f1,s->npc_has_context};
        if (p4_golden_npc_variant(definition,size,id,s ? &npc : NULL,&variant))
            return fail(error,error_capacity,"pending:M11m-costume-calendar-state");
        n = snprintf(name,sizeof name,"model/%s/n%u_%u.AMD",id < 0xc50u ? "npc" : "npc2",id,variant);
        break;
    }
    default: {
        char reason[96];
        snprintf(reason,sizeof reason,"pending:U12-model-kind-selector type=%u id=%u",(unsigned)type,(unsigned)id);
        return fail(error,error_capacity,reason);
    }
    }
    if (n < 4 || (size_t)n >= sizeof name || !out || !capacity)
        return fail(error,error_capacity,"Golden model name capacity");
    /* The registered predicate packs unsigned low-u16 types below three.
     * Persona/field/NPC remain direct; no source-presence retry or ID aliases. */
    if (packed && type < 3) {
        const char *base = strrchr(name,'/');
        name[n-3] = 'p'; name[n-2] = 'a'; name[n-1] = 'c';
        n = snprintf(out,capacity,"model/pack%s",base);
    } else n = snprintf(out,capacity,"%s",name);
    if (n < 0 || (size_t)n >= capacity) return fail(error,error_capacity,"Golden model name capacity");
    if (error && error_capacity) error[0] = 0;
    return 0;
}
static _Noreturn void refuse(const char *error)
{
    p4_game_table_admission_golden_fail(error,-1);
}
int p4_golden_game_model_path(uint32_t type, uint16_t id, int packed, char *out)
{
    uint8_t definition[1508];
    size_t size = 0;
    char error[256];
    /* Stage A (labelled deviation): the live costume, calendar, flag and encounter state of M11m has no producer yet. The player model is the normal (field, no
     * encounter) uniform with no costume suffix and not the special hero model, and an NPC takes the variant of the default state (selector f0 = 0, no secondary
     * selectors): its costume/season does not follow the calendar. Pending items: M11m-model-mode-current-encounter, M11m-costume-calendar-state, M11m-flag1438. */
    static const P4GoldenModelSelectors stage_a = {1, 0, 0, 0, 0, 0, 1, 0, 0};
    static int noted;
    if (!noted) {
        noted = 1;
        fprintf(stderr, "Golden model names: the costume/calendar state of the player and NPC models is the default (stage-A deviation: pending M11m)%c", 10);
    }
    if ((type & 0xffffu) == 5) {
        int fd = vfs_open("event/npc_def.dat",0);
        P4VfsOrigin origin;
        if (fd < 0) refuse("pending:U12-npc-definition-source");
        long long length = vfs_seek(fd,0,2);
        if (length != (long long)sizeof definition || vfs_origin(fd,&origin) || origin.kind != P4_VFS_GOLDEN ||
            vfs_seek(fd,0,0) < 0 || vfs_read(fd,definition,(int)sizeof definition) != (int)sizeof definition) {
            vfs_close(fd); refuse("pending:U12-npc-definition-source");
        }
        vfs_close(fd); size = sizeof definition;
    }
    if (p4_golden_game_model_name(type,id,&stage_a,size?definition:NULL,size,packed,out,256,error,sizeof error))
        refuse(error);
    return 1;
}
/* The same name as p4_golden_game_model_path, but 0 instead of the named refusal (the memory seam below tries it for a model it has no path for). */
static int model_path_try(uint32_t type, uint16_t id, int packed, char *out)
{
    uint8_t definition[1508];
    size_t size = 0;
    char error[256];
    static const P4GoldenModelSelectors stage_a = {1, 0, 0, 0, 0, 0, 1, 0, 0};
    if ((type & 0xffffu) == 5) {
        int fd = vfs_open("event/npc_def.dat",0);
        P4VfsOrigin origin;
        if (fd < 0) return 0;
        long long length = vfs_seek(fd,0,2);
        if (length != (long long)sizeof definition || vfs_origin(fd,&origin) || origin.kind != P4_VFS_GOLDEN ||
            vfs_seek(fd,0,0) < 0 || vfs_read(fd,definition,(int)sizeof definition) != (int)sizeof definition) {
            vfs_close(fd); return 0;
        }
        vfs_close(fd); size = sizeof definition;
    }
    return !p4_golden_game_model_name(type,id,&stage_a,size?definition:NULL,size,packed,out,256,error,sizeof error);
}
static GameModel *find(const void *model)
{
    for (GameModel *r = models; r; r = r->next) if (r->model == model) return r;
    return NULL;
}
static void put_pointer(void *model, size_t offset, void *pointer)
{
    uint32_t guest = pointer ? P4_H2G(pointer) : 0;
    memcpy((uint8_t *)model + offset,&guest,4);
}
static void *get_pointer(void *model, size_t offset)
{
    uint32_t guest; memcpy(&guest,(uint8_t *)model + offset,4);
    return guest ? P4_G2H(guest) : NULL;
}
static uint32_t complete(int32_t alarm, void *user)
{
    GameModel *r = user;
    if (r->alarm == alarm) r->alarm = 0;
    return 0;
}
/* The guest's static logical-motion -> model-slot tables still hold the PS2 rows. Golden's are proven (docs/golden_mode/specs/re/l1-battle-motion-id-map-proof.json and
 * l1-battle-boss-motion-map-proof.json: Steam .sdata 0x90ae60 / .xpdata 0xaecbd8): the generic 3 x 34 genus rows are copied row by row (Golden[g*34 .. g*34+29] into 0x5f6ca0 + g*30, the
 * retained tail +90..95 untouched) and the boss formation map's first 30 bytes into 0x6355a0 (tail +30..31 untouched). After that the `animation` index a battle model is asked for is the
 * Golden model slot (clip ordinal slot + 1) and the MODEL0 timing rows (published from Golden) index the clips they describe. Published once, before the first model exists. */
static const uint8_t golden_genus_motion[3][34] = {
    {0, 2, 14, 13, 3, 4, 5, 6, 0, 16, 17, 18, 15, 7, 8, 9, 10, 1, 13, 19, 20, 22, 21, 12, 11, 6, 23, 24, 25, 26, 28, 29, 30, 31},
    {0, 3, 2, 1, 4, 4, 0, 4, 5, 8, 9, 10, 7, 0, 0, 0, 0, 0, 1, 11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {0, 1, 2, 3, 4, 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}};
static const uint8_t golden_boss_motion[34] = {0, 3, 2, 1, 4, 4, 0, 4, 5, 8, 9, 10, 7, 12, 13, 14, 15, 17, 1, 11, 0, 0, 0, 16, 12, 0, 6, 18, 0, 0, 0, 0, 0, 0};
#define GENUS_MOTION_TABLE 0x005f6ca0u
#define BOSS_MOTION_TABLE 0x006355a0u
static void motion_tables_publish(void)
{
    static int done;
    if (done || !p4_golden_game_models_active()) return;
    done = 1;
    for (unsigned g = 0; g < 3; ++g) memcpy(P4_G2H(GENUS_MOTION_TABLE + 30u * g), golden_genus_motion[g], 30);
    memcpy(P4_G2H(BOSS_MOTION_TABLE), golden_boss_motion, 30);
    fprintf(stderr, "Golden models: the guest's logical-motion tables (0x5f6ca0 genus rows, 0x6355a0 boss formation row) now hold Golden's rows%c", 10);
}
static void model_begin(void *model, const char *path, const uint8_t *memory, size_t memory_size)
{
    if (!p4_golden_game_models_active()) return;
    motion_tables_publish();
    if (!model || !((path && *path) || memory) || find(model)) {
        uint16_t t = 0, i = 0;
        if (model) { memcpy(&t,(const uint8_t *)model + MODEL_TYPE,2); memcpy(&i,(const uint8_t *)model + MODEL_ID,2); }
        fprintf(stderr,"Golden model source identity refused: model %p type %u id %u path %s memory %p already known %d%c",model,(unsigned)t,(unsigned)i,path ? path : "(none)",(const void *)memory,model ? find(model) != NULL : 0,10);
        refuse("pending:U12-model-source-identity");
    }
    GameModel *r = calloc(1,sizeof *r);
    if (!r) refuse("Golden model pending allocation");
    r->model = model;
    char error[256] = "";
    /* Every in-game model (field objects, NPCs, party, enemies) is built without its EFFECT_* adjuncts and with the stage-A material leniency, as the field scenery is
     * (labelled stage-A deviation): an NPC such as the car N22801_0 carries multiple material layers that the native builder refuses (U05) */
    int object_model = 1;
    int previous_ignore = object_model ? p4_golden_model_ignore_effect_adjuncts(1) : 0;
    r->clump = memory ? p4_golden_model_load_memory(memory,memory_size,error,sizeof error) : p4_golden_model_load_ingame(path,error,sizeof error);
    if (object_model) p4_golden_model_ignore_effect_adjuncts(previous_ignore);
    if (!r->clump) { free(r); refuse(error); }
    r->alarm = p4pc_set_frame_boundary_alarm(complete,r);
    if (r->alarm < 0) {
        /* A field with many models (NPCs, objects) creates more than the 16 alarm slots within one frame (seen in an unpaced run): the model is published once a slot is free */
        r->alarm = 0; r->deferred = 1;
    }
    r->next = models; models = r;
}
void p4_golden_game_model_begin(void *model, const char *path) { model_begin(model,path,NULL,0); }
/* The eight Golden title characters (title/title.bin fc001..fc008_title01.AMD == the PS2 tc01..tc08.RMD, title-models-golden-vs-ps2.md) carry ONE motion = the PS2 animation id 2;
 * the PS2 idle clips (ids 0 and 1) have no Golden clip. Until a time driver forwards the motion, the character holds frame 0 of that motion and every motion request is a no-op. */
#define CLIP_TICK_US 16667u         /* one PS2 frame */
#define CLIP_SECONDS (20.0 / 30.0)  /* Golden's one motion: frames 0..20 at 30 fps = the PS2 title clip id 2 (0.667 s in all eight characters) */
static void hold_title_pose(void *clump)
{
    char error[160] = "";
    if (p4_golden_model_play_physical(clump, 0, 1, 0.0, 0, error, sizeof error))
        fprintf(stderr, "Golden title model: no motion to hold (%s), the model stays at its rest pose%c", error, 10);
}
/* Time driver of the title reaction clip (title-models-golden-vs-ps2.md U08): PS2 animation id 2 of a title character plays Golden's one motion once from frame 0 to
 * frame 20 and holds the last frame (= the rest pose of a loop); the idle clips (ids 0 and 1) have no Golden clip and stay no-ops. */
static uint32_t clip_tick(int32_t alarm, void *user)
{
    GameModel *r = user;
    char error[160] = "";
    (void)alarm;
    if (!r->clip_alarm) return 0;
    r->clip_seconds += CLIP_TICK_US / 1e6;
    if (r->clip_seconds > CLIP_SECONDS) r->clip_seconds = CLIP_SECONDS;
    if (p4_golden_model_play_physical(r->clump, 0, 1, r->clip_seconds, 0, error, sizeof error)) {
        fprintf(stderr, "Golden title model: the reaction clip stopped (%s)%c", error, 10);
        r->clip_alarm = 0;
        return 0;
    }
    if (r->clip_seconds >= CLIP_SECONDS) { r->clip_alarm = 0; return 0; }
    return CLIP_TICK_US;
}
static void clip_stop(GameModel *r)
{
    if (r->clip_alarm) { p4pc_cancel_alarm(r->clip_alarm); r->clip_alarm = 0; }
}
int p4_golden_game_model_poll(void *model)
{
    GameModel *r = find(model);
    if (!r) refuse("pending:U12-model-memory-source");
    {   /* a model created with the synchronous flag (0x4000: an effect's model, mdlCreateModelObjectFromMemory flags 1) is read by its creator right after the call: no frame-boundary wait */
        uint32_t flags; memcpy(&flags,(const uint8_t *)model + 0xd8,4);
        if ((flags & 0x4000u) && (r->alarm || r->deferred)) {
            if (r->alarm) { p4pc_cancel_alarm(r->alarm); r->alarm = 0; }
            r->deferred = 0;
        }
    }
    if (r->deferred) {
        int32_t alarm = p4pc_set_frame_boundary_alarm(complete,r);
        if (alarm > 0) { r->alarm = alarm; r->deferred = 0; }
        return 0;
    }
    if (r->alarm) return 0;
    if (!r->published) {
        put_pointer(model,MODEL_CLUMP,r->clump);
        r->published = 1;
    }
    return 1;
}
void p4_golden_game_model_copy(void *source, void *destination)
{
    GameModel *from = find(source);
    if (!from || !from->published || find(destination)) refuse("pending:U12-model-cache-source");
    GameModel *r = calloc(1,sizeof *r);
    if (!r) refuse("Golden model clone allocation");
    r->model = destination;
    char error[256] = "";
    /* the clone is built the way its source was (in-game models are built without their EFFECT_* adjuncts and with the stage-A material leniency; a floor enemy's slot tint clones the model) */
    int previous_ignore = p4_golden_model_ignore_effect_adjuncts(1);
    r->clump = p4_golden_model_clone(from->clump,error,sizeof error);
    p4_golden_model_ignore_effect_adjuncts(previous_ignore);
    if (!r->clump) { free(r); refuse(error); }
    r->published = 1;
    r->inert = from->inert;
    r->door = from->door;       /* the cloned part keeps its door objects' kind (FldResource_CloneRotated clones the child models of a part) */
    r->hold_pose = from->hold_pose;
    if (r->hold_pose) hold_title_pose(r->clump);
    put_pointer(destination,MODEL_CLUMP,r->clump);
    r->next = models; models = r;
}
void p4_golden_game_model_release(void *model)
{
    GameModel **slot = &models;
    while (*slot && (*slot)->model != model) slot = &(*slot)->next;
    if (!*slot) return;
    GameModel *r = *slot; *slot = r->next;
    if (r->alarm) p4pc_cancel_alarm(r->alarm);
    clip_stop(r);
    p4_golden_model_destroy(r->clump);
    put_pointer(model,MODEL_CLUMP,NULL);
    /* A not-yet-ready model still owns its ordinary auxiliary allocation. */
    if (get_pointer(model,MODEL_AUX)) {
        extern void mdlFreeAuxBlock(void *model);
        mdlFreeAuxBlock(model);
    }
    free(r);
}
void p4_golden_game_model_memory_refuse(void) { refuse("pending:U12-model-memory-source"); }
/* The PS2 field data task reads FIELD/BASE.RMD from the volume and builds the base model from that memory (type 4, id 2000).
 * The Golden VFS serves the volume file as Golden's own field/base.AMD, byte for byte; the model is then built from the
 * native source, not from the PS2 bytes. Identity is proved by comparing the guest memory with the qualified file, named by its
 * volume key (the VFS resolves Golden members only through its routes; the key yields Golden's AMD bytes). */
static const char *const qualified_memory_sources[] = {"field/base.RMD", "title/model/tc01.RMD", "title/model/tc02.RMD", "title/model/tc03.RMD", "title/model/tc04.RMD",
                                                         "title/model/tc05.RMD", "title/model/tc06.RMD", "title/model/tc07.RMD", "title/model/tc08.RMD"};
static int memory_is_source(const char *path, const uint8_t *memory, size_t size)
{
    uint8_t chunk[4096];
    P4VfsOrigin origin;
    int fd = vfs_open(path,0), same = 0;
    if (fd < 0) return 0;
    if (vfs_seek(fd,0,2) == (long long)size && !vfs_origin(fd,&origin) && origin.kind == P4_VFS_GOLDEN &&
        vfs_seek(fd,0,0) == 0) {
        size_t done = 0;
        same = 1;
        while (same && done < size) {
            size_t n = size - done < sizeof chunk ? size - done : sizeof chunk;
            if (vfs_read(fd,chunk,(int)n) != (int)n || memcmp(chunk,memory + done,n)) same = 0;
            done += n;
        }
    }
    vfs_close(fd);
    return same;
}
/* A packed model (model/pack/<name>.pac): the VFS serves it as the PS2 kind-1 archive {AMD, sound bank}; the pair the guest hands over is entry 0, the AMD member: its 0x100-byte header names the size
 * (u32 at +0xFC) and the payload follows. The memory is that member when the size matches and every byte is equal. */
static int memory_is_pac_model(const char *path, const uint8_t *memory, size_t size)
{
    uint8_t chunk[4096];
    P4VfsOrigin origin;
    int fd = vfs_open(path,0), same = 0;
    if (fd < 0) return 0;
    uint8_t header[0x100];
    if (!vfs_origin(fd,&origin) && origin.kind == P4_VFS_GOLDEN && vfs_seek(fd,0,0) == 0 && vfs_read(fd,header,(int)sizeof header) == (int)sizeof header &&
        ((uint32_t)header[0xFC] | (uint32_t)header[0xFD] << 8 | (uint32_t)header[0xFE] << 16 | (uint32_t)header[0xFF] << 24) == (uint32_t)size) {
        size_t done = 0;
        same = 1;
        while (same && done < size) {
            size_t n = size - done < sizeof chunk ? size - done : sizeof chunk;
            if (vfs_read(fd,chunk,(int)n) != (int)n || memcmp(chunk,memory + done,n)) same = 0;
            done += n;
        }
    }
    vfs_close(fd);
    return same;
}
void p4_golden_game_model_memory(void *model, const void *pair)
{
    uint32_t guest, size;
    if (!pair) refuse("pending:U12-model-memory-source");
    memcpy(&guest,pair,4); memcpy(&size,(const uint8_t *)pair + 4,4);
    if (guest && size) {
        const uint8_t *memory = P4_G2H(guest);
        for (size_t i = 0; i < sizeof qualified_memory_sources / sizeof qualified_memory_sources[0]; ++i)
            if (memory_is_source(qualified_memory_sources[i],memory,size)) {
                p4_golden_game_model_begin(model,qualified_memory_sources[i]);
                /* The PS2 title task builds fifteen models (type 9, id 0xFF01) from memory: tc01..tc08 carry Golden's title characters (qualified sources 1..8), the seven shadow
                 * models carry the field base model, a two-bone placeholder with no motion records and none of the character nodes the title asks for. */
                uint16_t type, id;
                memcpy(&type,(const uint8_t *)model + MODEL_TYPE,2); memcpy(&id,(const uint8_t *)model + MODEL_ID,2);
                GameModel *r = find(model);
                if (r && type == 9 && id == 0xff01) {
                    r->inert = 1;                                                /* no node/motion producer: lookups answer "not found", motion requests do nothing */
                    if (i) { r->hold_pose = 1; hold_title_pose(r->clump); }      /* a real Golden title character (the other title members carry the base placeholder) */
                }
                return;
            }
    }
    /* A model the guest loaded from the volume itself (an event's attached or packed model, read through the filer and built from memory): when the memory is byte for byte the Golden file
     * its (type, id) selects, under either name form (the packed PAC of the PS2 pack form, or the plain AMD), the model is that file's native build (stage A: costume/calendar default,
     * PAC sound member not played). Anything else keeps the named refusal. */
    if (guest && size) {
        uint16_t type, id;
        char path[256];
        memcpy(&type,(const uint8_t *)model + MODEL_TYPE,2); memcpy(&id,(const uint8_t *)model + MODEL_ID,2);
        const uint8_t *memory = P4_G2H(guest);
        for (int packed = 1; packed >= 0; --packed)
            if (model_path_try(type,id,packed,path) && (packed ? memory_is_pac_model(path,memory,size) : memory_is_source(path,memory,size))) {
                static unsigned noted;
                if (noted++ < 12) fprintf(stderr,"Golden model memory: type %u id %u (%u bytes) is %s%c",(unsigned)type,(unsigned)id,(unsigned)size,path,10);
                p4_golden_game_model_begin(model,path);
                return;
            }
        /* No file by that name (the event asks for an NPC id Golden has no file for and uses a placeholder it holds in memory): a Golden AMD in memory is built as it is. */
        if (size >= 16 && (!memcmp(memory,"CHNK",4) || !memcmp(memory,"OMG.",4))) {
            static unsigned noted;
            if (noted++ < 12) fprintf(stderr,"Golden model memory: type %u id %u (%u bytes) is a Golden AMD held in memory, built as it is%c",(unsigned)type,(unsigned)id,(unsigned)size,10);
            model_begin(model,NULL,memory,size);
            return;
        }
        {
            uint8_t head[16] = {0};
            memcpy(head,P4_G2H(guest),size < sizeof head ? size : sizeof head);
            fprintf(stderr,"Golden model memory refused: type %u id %u, %u bytes at guest 0x%08x, head %02x%02x%02x%02x %02x%02x%02x%02x %02x%02x%02x%02x %02x%02x%02x%02x%c",(unsigned)type,(unsigned)id,(unsigned)size,(unsigned)guest,
                    head[0],head[1],head[2],head[3],head[4],head[5],head[6],head[7],head[8],head[9],head[10],head[11],head[12],head[13],head[14],head[15],10);
        }
    }
    refuse("pending:U12-model-memory-source");
}
/* ---- Field scenery ---------------------------------------------------------------------------------------------------------------------------
 * One native clump per PS2 field resource (FldResource: majorId s16 at +4, minorId s16 at +6, main scenery clump word at +8). The record keys the clump by the resource's
 * host address; it is released by FldResource_Destroy before the PS2 code frees the resource. */
typedef struct FieldObject {
    P4GoldenFieldObject o;
    void *frame;                    /* RwFrame carrying the placement (child of the scenery clump's root frame; freed with the clump) */
    uint16_t entry_type, entry_flags;
    int has_entry;
    char key[48];                   /* VFS key of the object's model */
} FieldObject;
typedef struct FieldScenery { struct FieldScenery *next; const void *resource; void *clump, *hit; unsigned major, minor; FieldObject *objects; size_t object_count; } FieldScenery;
static FieldScenery *sceneries;
static int bone_translation_euler(const P4GoldenModel *m, uint32_t node, float t[3], float e[3])
{
    t[0] = t[1] = t[2] = e[0] = e[1] = e[2] = 0;
    for (uint32_t i = m->nodes[node].first; i != P4_GOLDEN_MODEL_NONE; i = m->nodes[i].next) {
        uint32_t type = m->nodes[i].type;
        float *v = type == 0x8048 ? t : type == 0x8049 ? e : NULL;
        if (!v) continue;
        const uint8_t *p = m->bytes + m->nodes[i].args;
        for (unsigned k = 0; k < 3; ++k) {
            uint32_t u = (uint32_t)p[k * 4] | (uint32_t)p[k * 4 + 1] << 8 | (uint32_t)p[k * 4 + 2] << 16 | (uint32_t)p[k * 4 + 3] << 24;
            memcpy(&v[k], &u, 4);
            if (!isfinite(v[k])) return -1;
        }
    }
    return 0;
}
/* The field model's P3FieldPos bones are the field's objects (field-object-metadata-golden-vs-ps2.md): every one gets a placement frame (anchors for scripts included), the
 * ones the PS2 loader makes an entry for also a model key. Frames are children of the clump's root frame, so the clump frees them. */
static void build_field_objects(FieldScenery *s)
{
    const P4GoldenModelScene *scene = p4_golden_model_scene_of(s->clump);
    void *root = get_pointer(s->clump, 4);
    if (!scene || !root) return;
    const P4GoldenModel *m = &scene->source;
    unsigned model_major = s->major >= 60 && s->major < 70 ? s->major - 20 : s->major, arc_major, arc_minor;
    p4_golden_rmd_arc(s->major, s->minor, &arc_major, &arc_minor);
    size_t entries = 0;
    for (uint32_t b = 0; b < scene->bone_count; ++b) {
        const P4GoldenModelNode *n = &m->nodes[scene->bones[b].node];
        P4GoldenFieldObject o;
        if (!p4_golden_p3_parse_name((const char *)m->bytes + n->name, n->name_size, &o)) continue;
        float t[3], e[3], rw[16];
        if (bone_translation_euler(m, scene->bones[b].node, t, e)) continue;
        FieldObject *grown = realloc(s->objects, (s->object_count + 1) * sizeof *grown);
        if (!grown) return;
        s->objects = grown;
        FieldObject *f = &s->objects[s->object_count];
        memset(f, 0, sizeof *f);
        f->o = o;
        p4_golden_p3_pose(t, e, rw);
        f->frame = RwFrameCreate();
        if (!f->frame) return;
        func_003e9cb0(f->frame, rw, 0);
        RwFrameAddChild(root, f->frame);
        if (p4_golden_field_object_entry(&o, &f->entry_type, &f->entry_flags)) {
            f->has_entry = 1;
            f->entry_flags |= 1;    /* animated objects are held static: the Golden motion route into the PS2 object animation is not built (labelled stage-A deviation) */
            if (o.type == 0) snprintf(f->key, sizeof f->key, "FIELD/OBJ/F%03u_%03u/M%03u_%03u.AMD", arc_major, arc_minor, model_major, (unsigned)o.id);
            else snprintf(f->key, sizeof f->key, "FIELD/GRMD/FOBJ%03u.AMD", (unsigned)o.id);
            ++entries;
        }
        ++s->object_count;
    }
    fprintf(stderr, "Golden field objects f%03u_%03u: %zu placed objects, %zu with a model entry%c", s->major, s->minor, s->object_count, entries, 10);
}
/* The guest copy of a field object's model key. p4_gport_str interns by the ADDRESS of the string in never-freed port memory, so a key array that lives in a per-visit FieldObject took a new slot on every
 * field visit and the port half ran out (the town map field f001_001, a few dozen visits in): the copies are interned here by content, once per distinct key. */
static uint32_t object_key_guest(const char *key)
{
    static struct { char *text; uint32_t guest; } table[1024];
    static size_t used;
    for (size_t i = 0; i < used; ++i) if (!strcmp(table[i].text, key)) return table[i].guest;
    if (used == sizeof table / sizeof table[0]) refuse("Golden field object key table full");
    char *copy = strdup(key);
    if (!copy) refuse("Golden field object key allocation");
    uint32_t guest = p4_gport_str(copy);
    if (!guest) refuse("Golden field object key: port-owned guest storage exhausted");
    table[used].text = copy; table[used].guest = guest;
    return table[used++].guest;
}
int p4_golden_game_field_objects(void *resource)
{
    FieldScenery *s = sceneries;
    while (s && s->resource != resource) s = s->next;
    if (!s) return 0;
    uint8_t *res = resource;
    uint32_t count;
    memcpy(&count, res + 0x11C, 4);
    for (size_t i = 0; i < s->object_count; ++i) {
        FieldObject *f = &s->objects[i];
        if (!f->has_entry) continue;
        if (count >= 96) { fprintf(stderr, "Golden field objects f%03u_%03u: more than 96 entries, the rest are dropped%c", s->major, s->minor, 10); break; }
        /* A model the native path cannot build is skipped here: the model manager's own load refuses fatally, and a field object is not worth that. */
        char error[256] = "";
        int previous = p4_golden_model_ignore_effect_adjuncts(1);
        void *probe = p4_golden_model_load_ingame(f->key, error, sizeof error);
        p4_golden_model_ignore_effect_adjuncts(previous);
        if (!probe) {
            fprintf(stderr, "Golden field objects f%03u_%03u: Resid %u (%s) has no native model (%s); skipped%c", s->major, s->minor, (unsigned)f->o.resid, f->key,
                    error[0] ? error : "not served", 10);
            continue;
        }
        p4_golden_model_destroy(probe);
        extern void *mdlCreateModelObjectFromData(uint32_t type, uint16_t id, void *path, uint32_t flags);
        void *model = mdlCreateModelObjectFromData(4, f->entry_type == 2 ? (uint16_t)(f->o.id + 0x3E8) : f->o.id, P4_G2H(object_key_guest(f->key)), 0);
        if (!model) continue;
        { GameModel *door = find(model); if (door) door->door = (f->o.flags & 2u) ? 2 : (f->o.flags & 1u) ? 1 : 0; }
        uint8_t *e = res + 0x120 + 0x18 * (size_t)count;
        uint32_t frame = P4_H2G(f->frame), mdl = P4_H2G(model);
        uint16_t v;
        memset(e, 0, 0x18);
        v = f->entry_type; memcpy(e, &v, 2);
        v = f->entry_flags; memcpy(e + 2, &v, 2);
        v = f->o.resid; memcpy(e + 4, &v, 2);
        memcpy(e + 8, &frame, 4); memcpy(e + 12, &mdl, 4);
        ++count;
    }
    memcpy(res + 0x11C, &count, 4);
    return 1;
}
uint32_t p4_golden_game_field_frame_for_id(const void *resource, int32_t entry_id, int32_t *flags_out)
{
    const FieldScenery *s = sceneries;
    while (s && s->resource != resource) s = s->next;
    if (!s) return 0;
    for (size_t i = 0; i < s->object_count; ++i) {
        const FieldObject *f = &s->objects[i];
        if (f->o.resid != (uint16_t)entry_id) continue;
        if (flags_out) *flags_out = (f->o.flags & (2u | 0x200000u)) ? 1 : 0;
        return P4_H2G(f->frame);
    }
    return 0;
}
void *p4_golden_game_field_scenery(void *resource)
{
    if (!p4_golden_game_models_active() || !resource) return NULL;
    for (const FieldScenery *s = sceneries; s; s = s->next)
        if (s->resource == resource) {
            static unsigned logged;
            if (logged < 8) { ++logged; fprintf(stderr, "Golden field scenery f%03u_%03u: the resource already owns its native model; none installed again (the main clump slot is empty)%c", (unsigned)s->major, (unsigned)s->minor, 10); }
            return NULL;
        }
    uint16_t major, minor;
    memcpy(&major, (const uint8_t *)resource + 4, 2); memcpy(&minor, (const uint8_t *)resource + 6, 2);
    char key[40], error[256] = "";
    snprintf(key, sizeof key, "FIELD/MODEL/F%03u_%03u.AMD", (unsigned)major % 1000u, (unsigned)minor % 1000u);
    /* Field scenery is built without its EFFECT_* adjuncts (water/tree/lamp effects; the native effect path is M8f): labelled stage-A deviation */
    int previous_ignore = p4_golden_model_ignore_effect_adjuncts(1);
    int previous_space = p4_golden_model_ps2_space(1);
    void *clump = p4_golden_model_load_ingame(key, error, sizeof error);
    /* A dungeon floor's pieces (majors 40..49, minor = piece number) live as members fNNN_PPP.AMD of the floor's model arcs fNNN_000/001/002.arc (route form Fnnn_ppp_k.AMD, k = arc minor) */
    for (unsigned arc = 0; !clump && major >= 40 && major <= 49 && arc < 3; ++arc) {
        snprintf(key, sizeof key, "FIELD/MODEL/F%03u_%03u_%u.AMD", (unsigned)major, (unsigned)minor % 1000u, arc);
        error[0] = 0;
        clump = p4_golden_model_load_ingame(key, error, sizeof error);
    }
    p4_golden_model_ps2_space(previous_space);
    p4_golden_model_ignore_effect_adjuncts(previous_ignore);
    if (!clump) {
        fprintf(stderr, "Golden field scenery f%03u_%03u: no native model (%s); the field stays without scenery (labelled stage-A deviation)%c", (unsigned)major, (unsigned)minor,
                error[0] ? error : "not served", 10);
        return NULL;
    }
    FieldScenery *s = calloc(1, sizeof *s);
    if (!s) { p4_golden_model_destroy(clump); return NULL; }
    s->resource = resource; s->clump = clump; s->major = major; s->minor = minor; s->next = sceneries; sceneries = s;
    /* The field's collision volume (hNNN_MMM.AMD: the atari_NN parts, same space as the scenery) is the resource's main clump slot, as the dungeon parts' hit volume is; a field without one has no collision */
    {
        char hkey[40], herror[256] = "";
        snprintf(hkey, sizeof hkey, "FIELD/MODEL/H%03u_%03u.AMD", (unsigned)major % 1000u, (unsigned)minor % 1000u);
        int hprev = p4_golden_model_ignore_effect_adjuncts(1), hspace = p4_golden_model_ps2_space(1);
        if (major < 40 || major > 59) s->hit = p4_golden_model_load_ingame(hkey, herror, sizeof herror);
        /* a dungeon part: hNNN_PPP.AMD sits in the same one of the floor's three arcs as the part's scenery */
        for (unsigned arc = 0; !s->hit && major >= 40 && major <= 59 && arc < 3; ++arc) {
            snprintf(hkey, sizeof hkey, "FIELD/MODEL/H%03u_%03u_%u.AMD", (unsigned)major, (unsigned)minor % 1000u, arc);
            herror[0] = 0;
            s->hit = p4_golden_model_load_ingame(hkey, herror, sizeof herror);
        }
        p4_golden_model_ps2_space(hspace);
        p4_golden_model_ignore_effect_adjuncts(hprev);
        fprintf(stderr, "Golden field hit volume f%03u_%03u: %s%s%s%c", major, minor, s->hit ? "native collision clump installed" : "none (", s->hit ? "" : (herror[0] ? herror : "not served"), s->hit ? "" : "); the field has no collision", 10);
    }
    build_field_objects(s);
    fprintf(stderr, "Golden field scenery f%03u_%03u: native model installed as the main scenery clump%c", (unsigned)major, (unsigned)minor, 10);
    return clump;
}
/* FldStepRefreshBandResVisibility asks whether a field model's clump carries the RenderWare user data per4DungeonDoor (kind 1: play the open request when the cell opens) or per4DungeonDoorCollis (kind 2:
 * switch the collision off): a native Golden door object (the bones named ..._door and ..._door_atari) answers yes, so a closed door opens when its cell does (the open motion itself is the no-op of every
 * in-game model: the door keeps its closed pose, stage-A deviation pending U08), instead of blocking the corridor for good. `model` is the guest address of the model object. */
int p4_golden_game_door_model(int32_t model, int kind)
{
    if (!p4_golden_game_models_active() || model <= 0) return 0;
    const GameModel *r = find(P4_G2H((uint32_t)model));
    if (r && r->door) {
        static int traced; static const char *on;
        if (!on) on = getenv("P4PC_DOOR_TRACE") ? "1" : "0";
        if (on[0] == '1' && traced < 40 && r->door == kind) fprintf(stderr, "Golden door query: model %08x kind %d%c", (unsigned)model, kind, 10), traced++;
    }
    return r && r->door == kind;
}
void *p4_golden_game_field_hit(const void *resource)
{
    for (const FieldScenery *s = sceneries; s; s = s->next)
        if (s->resource == resource) return s->hit;
    return NULL;
}
uint32_t p4_golden_game_field_hit_slot(const void *resource)
{
    void *hit = p4_golden_game_field_hit(resource);
    return hit ? P4_H2G(hit) : 0u;
}
/* The guest's script/message pool (sdkMalloc.c poolAlloc, set up once at boot by the kernel init): 0x62000 bytes on the PS2, enough for its field scripts; Golden's are up to 200 KB each
 * and the pool held the field script, the event scripts and the message banks together, so Golden mode asks for 4 MiB (hook in config/mirror_fixes.txt). */
unsigned p4_golden_pool_bytes(void)
{
    return p4_game_mode() == P4_GAME_MODE_GOLDEN ? 0x400000u : 0x62000u;
}
int p4_golden_game_field_scenery_owned(const void *resource)
{
    for (const FieldScenery *s = sceneries; s; s = s->next)
        if (s->resource == resource) return 1;
    return 0;
}
void p4_golden_game_field_scenery_release(void *resource)
{
    FieldScenery **slot = &sceneries;
    while (*slot && (*slot)->resource != resource) slot = &(*slot)->next;
    if (!*slot) return;
    FieldScenery *s = *slot; *slot = s->next;
    put_pointer(resource, 8, NULL);
    if (s->hit) p4_golden_model_destroy(s->hit);
    p4_golden_model_destroy(s->clump);
    free(s->objects);
    free(s);
}
int p4_golden_game_model_inert(void *model)
{
    GameModel *r = find(model);
    return r && r->inert;
}
int p4_golden_game_model_inert_motion(void *model, int animation)
{
    GameModel *r = find(model);
    if (!r || !r->inert) return 0;
    if (animation == 2 && r->hold_pose && r->published) {
        char error[160] = "";
        clip_stop(r);
        r->clip_seconds = 0.0;
        if (p4_golden_model_play_physical(r->clump, 0, 1, 0.0, 0, error, sizeof error)) {
            fprintf(stderr, "Golden title model: the reaction clip cannot start (%s)%c", error, 10);
            return 1;
        }
        r->clip_alarm = p4pc_set_alarm(CLIP_TICK_US, clip_tick, r);
        if (r->clip_alarm < 0) r->clip_alarm = 0;
    }
    return 1;
}
/* Stage A (labelled deviation, specs title-bin / M8c3 U08 and U09): an in-game Golden model has no producer for the PS2 motion ids (the record-to-clip route is
 * open) and no helper/node namespace for the PS2 traversal indices, so its motion requests change nothing (the model keeps its bind pose) and its node
 * lookups answer "not found"; each distinct request is logged (a bounded number of lines). 0 for a model this module does not own. */
int p4_golden_game_model_motion_noop(void *model, int animation)
{
    static unsigned logged;
    const GameModel *r = find(model);
    if (!r) return 0;
    if (logged < 48) {
        uint16_t type = 0, id = 0;
        memcpy(&type, (const uint8_t *)model + MODEL_TYPE, 2); memcpy(&id, (const uint8_t *)model + MODEL_ID, 2);
        ++logged;
        fprintf(stderr, "Golden model: animation request %d on type %u id %u -> %s (stage-A in-game motion route; the PS2 dispatch is skipped)%c", animation, (unsigned)type, (unsigned)id,
                r->mot_active && r->mot_animation == animation ? "Golden clip ordinal" : "no Golden clip (static pose)", 10);
        if (r->mot_active && r->mot_animation == animation) fprintf(stderr, "Golden model: ... ordinal %u%s%c", (unsigned)r->mot_ordinal, r->mot_loop ? " looped" : "", 10);
    }
    return 1;
}
extern void mdlRequestMotionAnim(uint8_t *state, int16_t animation, uint16_t frame);
void p4_golden_game_model_se_request(void *model, uint32_t layer, int animation, unsigned frame, int flags)
{
    uint8_t *m = (uint8_t *)model;
    uint16_t type = 0;
    uint32_t state = 0;
    if (!find(model) || (layer & 0xffffu) != 0 || (flags & 0x40)) return;
    memcpy(&type, m + MODEL_TYPE, 2);
    memcpy(&state, m + 0x2d0, 4);
    if (type != 2 || !state) return;                       /* enemy models with a sound state only */
    uint16_t bits;
    memcpy(&bits, m + 0x2e0, 2);
    bits = (flags & 0x100) ? (uint16_t)(bits & ~0x20u) : (uint16_t)(bits | 0x20u);
    memcpy(m + 0x2e0, &bits, 2);
    /* A boss model (its bank was built from cues named after the animation ids): any animation id with cues starts one of its sequences. The PS2 request of an animation
     * 4 / 5 already creates the pending sound start (sequence animation - 4); the same request is made here and its sequence replaced by the pick. */
    {
        uint16_t id = 0;
        unsigned first = 0, n;
        char name[8];
        memcpy(&id, m + MODEL_ID, 2);
        snprintf(name, sizeof name, "em%03x", (unsigned)id);
        n = p4_golden_enemy_se_anim_sequences(name, (unsigned)animation, &first);
        if (n) {
            static uint32_t pick_state = 0x9e3779b9u;   /* the variants alternate by their own counter: the game's random numbers stay untouched */
            uint8_t *motion = m + 0x2d0;
            int16_t probe = 0x7fff, taken;
            pick_state = pick_state * 1664525u + 1013904223u;
            memcpy(motion + 4, &probe, 2);
            mdlRequestMotionAnim(motion, 4, (uint16_t)frame);
            memcpy(&taken, motion + 4, 2);
            if (taken == 4) {   /* the pending start was created: MdlMotionState.pendingKind (+0x22) is the sequence, animation (+4) the real id */
                const int16_t kind = (int16_t)(first + (pick_state >> 16) % n), real = (int16_t)animation;
                memcpy(motion + 0x22, &kind, 2);
                memcpy(motion + 4, &real, 2);
            }
            return;
        }
    }
    mdlRequestMotionAnim(m + 0x2d0, (int16_t)animation, (uint16_t)frame);
}
int p4_golden_game_model_node_missing(void *model)
{
    static unsigned logged;
    if (!find(model)) return 0;
    if (logged < 16) { ++logged; fprintf(stderr, "Golden model: a PS2 node/helper lookup on an in-game model answers not found (stage-A deviation: pending U09)%c", 10); }
    return 1;
}

/* The town map screen (FldLmapUpdate): the PS2 UI has five slots (School, Shopping, Junes, Flood Plain, Dojima Residence) and starts the procedure `slot + 1` of the map script;
 * Golden's list holds AREA ids (golden_lmap.c, P4G.exe 0x669570): the base list is the areas 0, 1, 2, 3, 5 and the procedure is `area + 1`, so slot 4 starts sel_005 (the Dojima
 * Residence), not sel_004 (School Road), and CALL_LMAP's argument is an area (the Dojima exterior passes 5) whose list entry the cursor starts on. Golden appends Shichiri Beach
 * (8), Okina City (6) and Mt. Yasogami (7) by the play data's flags [[0x4E1CE40] + 0x194] (flags 3232..3263, the same flag array the port keeps at 0x0079B1CC) and pages the
 * list five entries at a time: the PS2 map UI has five slots, so the entries past the fifth are a second page toggled by Triangle (offered only when the flags give a sixth
 * entry) and drawn as a name panel over the PS2 list (golden_lmap_page.c, queued into the last ordering bucket); the cursor stays on the entries that exist. Labelled deviation: Golden
 * scrolls one list, the PS2 slots and their art stay the five of page one. (Kept in this file because it reads the guest pad words like the rest of the in-game Golden glue.) */
#define LMAP_FLAG_ARRAY 0x0079B1CCu
#define LMAP_FLAG_WORD 101u              /* [[0x4E1CE40] + 0x194] / 4: flags 3232..3263 */
static int lmap_page;
static int lmap_preview;
static P4GoldenLmapList lmap_list;
static unsigned lmap_flags(void)
{
    static int forced_read;
    static unsigned forced;
    if (!forced_read) {   /* a witness diagnostic (hidden runs): P4PC_GOLDEN_LMAP_FORCE_FLAGS=<hex> ORs bits of the flag dword in, as the script flags would */
        const char *raw = getenv("P4PC_GOLDEN_LMAP_FORCE_FLAGS");
        forced = raw && *raw ? (unsigned)strtoul(raw, NULL, 16) : 0;
        forced_read = 1;
    }
    return *P4_GPTR(uint32_t, LMAP_FLAG_ARRAY + 4u * LMAP_FLAG_WORD) | forced;
}
void p4_golden_lmap_page_poll(int *selected_slot, int date_index)
{
    if (!p4_golden_game_models_active()) return;
    p4_golden_lmap_list(lmap_flags(), date_index, lmap_preview, &lmap_list);
    const int pages = p4_golden_lmap_list_pages(&lmap_list);
    if (pages < 2) lmap_page = 0;
    else if (*(const uint8_t *)P4_G2H(0x008C024Eu) & 0x10u) {
        lmap_page ^= 1;
        fprintf(stderr, "Golden town map: page %d of %d (%d entries; flags %08x)%c", lmap_page + 1, pages, lmap_list.count, lmap_flags(), 10);
    }
    if (lmap_page) {
        int last = 0;
        while (last + 1 < P4_GOLDEN_LMAP_PAGE && p4_golden_lmap_list_area(&lmap_list, 1, last + 1) >= 0) ++last;
        if (*selected_slot > last) *selected_slot = last;
        const char *rows[3];
        int count = 0;
        for (; count < 3; ++count) {
            const int area = p4_golden_lmap_list_area(&lmap_list, 1, count);
            rows[count] = area >= 0 ? p4_golden_lmap_area_name(area) : NULL;
            if (!rows[count]) break;
        }
        p4_golden_lmap_page_draw(rows, count, *selected_slot, "Triangle: first page");
    }
}
void p4_golden_lmap_destroyed(void) { lmap_page = 0; }
int p4_golden_lmap_proc(int proc)
{
    if (!p4_golden_game_models_active()) return proc;
    const int page = lmap_page, slot = proc - 1;
    lmap_page = 0;
    int result = p4_golden_lmap_list_proc(&lmap_list, page, slot, -1);
    if (result < 0) result = p4_golden_lmap_list_proc(&lmap_list, 0, slot, proc);
    fprintf(stderr, "Golden town map: slot %d page %d -> lmap.bf procedure %d (area %d)%c", slot, page, result, result - 1, 10);
    return result;
}
int p4_golden_lmap_start_slot(int area, int preview)
{
    if (!p4_golden_game_models_active()) return area;
    lmap_preview = preview == 1;   /* FldLmapCreate's enableToggle is the constructor's mode flag of 0x669570 ([esi + 0x10]) */
    p4_golden_lmap_list(lmap_flags(), 0, lmap_preview, &lmap_list);   /* the date index is not needed for an area on page one; a later poll recomputes the list */
    const int index = p4_golden_lmap_list_index(&lmap_list, area);
    lmap_page = index / P4_GOLDEN_LMAP_PAGE;
    fprintf(stderr, "Golden town map: CALL_LMAP area %d starts on list entry %d (page %d slot %d)%c", area, index, lmap_page + 1, index % P4_GOLDEN_LMAP_PAGE, 10);
    return index % P4_GOLDEN_LMAP_PAGE;
}

/* Stage A (labelled deviation, pending U08): the layer clock of an in-game Golden model. The PS2 code reads a layer's animation index (+0xF0) and clock
 * (+0xF8, mdlGetLayerWeight) from the model's layer record (0xA4 bytes at +0xEC) and some waits depend on the clock advancing (the Cross attack of a dungeon
 * floor waits for the frame of its hit window and its end: FldEvent_FieldToBattle). A native model has no PS2 animation table, so the PS2 dispatch and advance
 * code do nothing and that wait never ended. A request records the animation (as mdlStartLayerAnimation does: flags bit 0, not-finished 0, index, clock 0) and
 * mdlAdvanceModel advances the clock by one tick of the layer's speed (mdlAdvanceLayer's arithmetic, `elapsed = factor * speed * p4_dt`); the pose stays the
 * bind pose and the motion length stays 0 (mdlGetLayerKeyTime), so the PS2's own "clock >= length" waits are already satisfied. */
#define LAYER_RECORD 0xEC
#define LAYER_SIZE 0xA4
static int clock_layer(const GameModel *r, uint32_t layer)
{
    if (!r || r->inert || layer > 1) return 0;
    const uint8_t *m = (const uint8_t *)r->model;
    uint32_t table; memcpy(&table, m + 0x120 + (size_t)layer * LAYER_SIZE, 4);
    uint32_t extra = 0; if (layer == 0) memcpy(&extra, m + 0x234, 4);
    return table == 0 && extra == 0;   /* no PS2 animation table: the PS2 code never touches this layer */
}
/* Physical clip ordinal (file order, 0 = the base clip) for the PS2 animation index `animation` asked of `model`, or -1 for none (docs/golden_mode/golden-stage-a-deviations.md, motion row).
 * Battle units (kinds 1 player, 2 enemy, 3/11 persona): the guest resolved the index through the tables published above, so it is the Golden slot and the clip is slot + 1.
 * The protagonist's field models (kinds 4 and 9, fc_01_xx): Golden's clips follow the PS2 field animation ids one to one (witnessed on fc_01_10 / fc_01_00: ordinals 0 and 1 idle, 2 and 3 the 26-frame
 * walk pair, 4 and 5 the 20-frame run pair, 9 / 10 / 11 idle / walk / run of the day-event triple), so the ordinal is the id.
 * The other party models (fc_02_xx .. fc_18_xx: four clips, base idle / 26-frame walk / empty / second idle): the PS2 idle ids 0, 1, 9 and 27 (FldCharacterAnimSelect) play the base clip and its move ids 2..5, 10, 11
 * (FldMoveAnimPrimary/Secondary: 2 for every follower) the walk cycle (ordinal 1); other ids keep their ordinal.
 * NPCs (kind 5): their ids come from Golden's own scripts, which name Golden's clips, so the ordinal is the id. Anything else (weapons, symbols, objects): no clip.
 * A missing clip falls back to the base clip at the tick. */
int p4_golden_game_motion_ordinal(const void *model, int animation)
{
    uint16_t type = 0, id = 0;
    if (animation < 0 || animation > 0x7f) return -1;
    memcpy(&type, (const uint8_t *)model + MODEL_TYPE, 2); memcpy(&id, (const uint8_t *)model + MODEL_ID, 2);
    switch (type & 0xffffu) {
    case 1: case 2: case 3: case 11: return animation + 1;
    case 4: case 9:
        if ((id >> 8) == 1) return animation;
        if (animation == 0 || animation == 1 || animation == 9 || animation == 27) return 0;
        if ((animation >= 2 && animation <= 5) || animation == 10 || animation == 11) return 1;
        return animation;
    case 5: return animation;
    default: return -1;
    }
}
int p4_golden_game_layer_present(void *model, int layer)
{
    static unsigned logged;
    GameModel *r = find(model);
    if (layer != 0 || !clock_layer(r, 0)) return 0;
    if (logged < 60) {
        uint16_t type = 0, id = 0;
        memcpy(&type, (const uint8_t *)model + MODEL_TYPE, 2); memcpy(&id, (const uint8_t *)model + MODEL_ID, 2);
        ++logged;
        fprintf(stderr, "Golden model: layer 0 of type %u id %u counts as present for the PS2 motion code (no PS2 animation table)%c", (unsigned)type, (unsigned)id, 10);
    }
    return 1;
}
void p4_golden_game_model_layer_request(void *model, uint32_t layer, int animation, unsigned frame, int flags)
{
    (void)frame;
    GameModel *r = find(model);
    if (!clock_layer(r, layer) || animation < 0) return;
    uint8_t *l = (uint8_t *)model + LAYER_RECORD + (size_t)layer * LAYER_SIZE;
    uint16_t f; memcpy(&f, l, 2);
    f = (uint16_t)((f & ~1u) | ((unsigned)flags & 1u));
    memcpy(l, &f, 2);
    /* the layer stays 'finished' (+2 = 1, as mdlInitSlotRecord leaves it): no producer ends a clip, and waits on the finished flag must keep passing */
    int16_t a = (int16_t)animation; memcpy(l + 4, &a, 2);
    float zero = 0.0f; memcpy(l + 0xC, &zero, 4);
    /* the in-game motion route (layer 0 only: the second layer is the PS2 overlay/face layer, which Golden's clips carry as material channels): the request selects the Golden clip that
     * mdlAdvanceModel then poses from the elapsed time; the layer record above (clock, finished flag) is unchanged, so no PS2 wait depends on the clip */
    if (layer == 0) {
        int ordinal = p4_golden_game_motion_ordinal(model, animation);
        r->mot_animation = animation;
        r->mot_loop = flags & 1;
        r->mot_seconds = 0.0;
        r->mot_bad = 0;
        r->mot_active = ordinal >= 0;
        r->mot_ordinal = ordinal >= 0 ? (uint32_t)ordinal : 0;
    }
}
void p4_golden_game_model_layers_tick(void *model)
{
    GameModel *r = find(model);
    if (!r) return;
    float factor; memcpy(&factor, P4_G2H(0x00761130u), 4);   /* iGpffff8040: the clock unit */
    for (uint32_t layer = 0; layer < 2; layer++) {
        if (!clock_layer(r, layer)) continue;
        uint8_t *l = (uint8_t *)model + LAYER_RECORD + (size_t)layer * LAYER_SIZE;
        int16_t a; memcpy(&a, l + 4, 2);
        if (a < 0) continue;
        float speed, t; memcpy(&speed, l + 8, 4); memcpy(&t, l + 0xC, 4);
        float elapsed = factor * speed;
        elapsed = elapsed * p4_dt;
        t = t + elapsed;
        memcpy(l + 0xC, &t, 4);
        if (layer == 0 && r->mot_active && !r->mot_bad && r->published) {
            char error[160] = "";
            /* the PS2 layer clock counts frames of 1/30 s (a clip's duration is its frame count / 30): factor * speed * p4_dt frames per update, p4_dt being the number of 30 Hz ticks of the update */
            r->mot_seconds += (double)(factor > 0.0f ? factor : 1.0f) * (double)(speed > 0.0f ? speed : 1.0f) * (double)p4_dt / 30.0;
            int previous = p4_golden_model_ignore_effect_adjuncts(1);          /* stage-A lenient pose: material/layer channels are skipped, the skeleton plays */
            int failed = p4_golden_model_play_physical(r->clump, 0, r->mot_ordinal, r->mot_seconds, r->mot_loop, error, sizeof error);
            if (failed && r->mot_ordinal != 0) {                                 /* no such clip in this model: its base clip (the idle stance) instead of the bind pose */
                static unsigned fallbacks;
                char again[160] = "";
                if (!p4_golden_model_play_physical(r->clump, 0, 0, r->mot_seconds, 1, again, sizeof again)) {
                    if (fallbacks < 24) { ++fallbacks; fprintf(stderr, "Golden model: clip ordinal %u (animation %d) is absent here (%s): the base clip plays instead%c", (unsigned)r->mot_ordinal, r->mot_animation, error, 10); }
                    r->mot_ordinal = 0; r->mot_loop = 1; failed = 0;
                }
            }
            p4_golden_model_ignore_effect_adjuncts(previous);
            if (failed) {
                static unsigned logged;
                r->mot_bad = 1;
                if (logged < 24) { ++logged; fprintf(stderr, "Golden model: clip ordinal %u (animation %d) cannot be posed (%s): the model keeps its pose%c", (unsigned)r->mot_ordinal, r->mot_animation, error, 10); }
            }
        }
    }
}
