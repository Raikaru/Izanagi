/* Native Golden source admission at the existing model manager's load/cache seams.
 * The guest registry still owns Model allocation, buckets, draw queue and destruction.
 * Host records own pending publication and native AMD resources, never guest pointers. */
#include "p4pc/golden_model_game.h"
#include "p4pc/golden_model.h"
#include "p4pc/golden_resources.h"
#include "p4pc/game_mode.h"
#include "p4pc/game_table_admission_native.h"
#include "p4pc/frame_alarm_seam.h"
#include "p4pc/platform.h"
#include "p4pc/guest.h"
#include "../files/vfs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MODEL_CLUMP 0xdc
#define MODEL_AUX 0x30c

typedef struct GameModel {
    struct GameModel *next;
    void *model, *clump;
    int32_t alarm;
    int published;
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
    case 3: n = snprintf(name,sizeof name,"model/persona/ps%03X.AMD",(unsigned)id); break;
    case 4: n = snprintf(name,sizeof name,"model/field/fc_%02u_%02u.AMD",id >> 8,id & 255u); break;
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
    default: return fail(error,error_capacity,"pending:U12-model-kind-selector");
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
    /* M11m asks the real current encounter before costume/flag/day inputs.
     * No typed Golden controller is bound here; NSO battle+0x1230 is not
     * an admitted Steam layout, and an absent provider is not no battle. */
    if ((type & 0xffffu) == 1)
        refuse("pending:M11m-model-mode-current-encounter; "
               "pending:M11m-costume-calendar-state; "
               "pending:M11m-flag1438-Steam-writer-BBV");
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
    if (p4_golden_game_model_name(type,id,NULL,size?definition:NULL,size,packed,out,256,error,sizeof error))
        refuse(error);
    return 1;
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
void p4_golden_game_model_begin(void *model, const char *path)
{
    if (!p4_golden_game_models_active()) return;
    if (!model || !path || !*path || find(model))
        refuse("pending:U12-model-source-identity");
    GameModel *r = calloc(1,sizeof *r);
    if (!r) refuse("Golden model pending allocation");
    r->model = model;
    char error[256] = "";
    r->clump = p4_golden_model_load_ingame(path,error,sizeof error);
    if (!r->clump) { free(r); refuse(error); }
    r->alarm = p4pc_set_frame_boundary_alarm(complete,r);
    if (r->alarm < 0) {
        p4_golden_model_destroy(r->clump); free(r); refuse("Golden model frame publication unavailable");
    }
    r->next = models; models = r;
}
int p4_golden_game_model_poll(void *model)
{
    GameModel *r = find(model);
    if (!r) refuse("pending:U12-model-memory-source");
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
    r->clump = p4_golden_model_clone(from->clump,error,sizeof error);
    if (!r->clump) { free(r); refuse(error); }
    r->published = 1;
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
void p4_golden_game_model_animation_refuse(void *model)
{
    if (find(model)) refuse("pending:U08-ingame-motion-record-route");
}
void p4_golden_game_model_attachment_refuse(void *model)
{
    if (find(model)) refuse("pending:U09-ingame-helper-namespace");
}
