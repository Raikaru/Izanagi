/* Production name/cache/publication bridge with synthetic RW/VFS boundaries.
 * Decoder/scene/image vectors separately exercise the real parser and renderer adapter. */
#include "p4pc/golden_model_game.h"
#include "p4pc/golden_model.h"
#include "p4pc/game_mode.h"
#include "p4pc/guest.h"
#include "p4pc/frame_alarm_seam.h"
#include "../src/platform/files/vfs.h"
#include "guest_test.h"
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

static P4GameMode mode=P4_GAME_MODE_GOLDEN;
static jmp_buf failure;
static char refused[256], loaded_path[768];
static unsigned loads, clones, destroys, cancels, auxiliary_frees, vfs_opens;
static uint8_t definition[1508];
static void *clumps[32];
static struct { uint32_t (*fn)(int32_t,void *); void *arg; } alarms[32];
P4GameMode p4_game_mode(void) { return mode; }
_Noreturn void p4_game_table_admission_golden_fail(const char *reason,int result)
{ (void)result; snprintf(refused,sizeof refused,"%s",reason); longjmp(failure,1); }
int32_t p4pc_set_frame_boundary_alarm(uint32_t (*fn)(int32_t,void *),void *arg)
{
    for (int i=1;i<32;++i) if (!alarms[i].fn) { alarms[i].fn=fn; alarms[i].arg=arg; return i; }
    return -1;
}
int32_t p4pc_cancel_alarm(int32_t id)
{ assert(id>0 && id<32 && alarms[id].fn); alarms[id].fn=NULL; ++cancels; return 0; }
static void frame(void)
{
    for (int i=1;i<32;++i) if (alarms[i].fn) {
        uint32_t (*fn)(int32_t,void *)=alarms[i].fn; void *arg=alarms[i].arg;
        alarms[i].fn=NULL; assert(!fn(i,arg));
    }
}
void *p4_golden_model_load_ingame(const char *path,char *error,size_t capacity)
{
    (void)error; (void)capacity;
    snprintf(loaded_path,sizeof loaded_path,"%s",path);
    void *p=clumps[loads+clones]; ++loads; return p;
}
void *p4_golden_model_clone(void *source,char *error,size_t capacity)
{
    (void)error; (void)capacity; assert(source);
    void *p=clumps[loads+clones]; ++clones; return p;
}
void p4_golden_model_destroy(void *clump) { assert(clump); ++destroys; }
void mdlFreeAuxBlock(void *model)
{ uint32_t zero=0; memcpy((uint8_t *)model+0x30c,&zero,4); ++auxiliary_frees; }
int vfs_open(const char *path,int flags)
{ assert(!strcmp(path,"event/npc_def.dat") && !flags); ++vfs_opens; return 1; }
long long vfs_seek(int fd,long long offset,int whence)
{ assert(fd==1 && !offset); return whence==2 ? sizeof definition : 0; }
int vfs_origin(int fd,P4VfsOrigin *origin)
{ assert(fd==1); memset(origin,0,sizeof *origin); origin->kind=P4_VFS_GOLDEN; return 0; }
int vfs_read(int fd,void *bytes,int size)
{ assert(fd==1 && size==(int)sizeof definition); memcpy(bytes,definition,sizeof definition); return size; }
int vfs_close(int fd) { assert(fd==1); return 0; }
static uint32_t clump_word(void *model) { uint32_t n; memcpy(&n,(uint8_t *)model+0xdc,4); return n; }
static void expect_name(uint32_t type,uint16_t id,int packed,const char *expected)
{
    char out[256],error[256];
    assert(!p4_golden_game_model_name(type,id,NULL,definition,sizeof definition,packed,out,sizeof out,error,sizeof error));
    assert(!strcmp(out,expected));
}
int main(void)
{
    assert(!p4t_guest_init());
    for (unsigned i=0;i<32;++i) clumps[i]=p4t_galloc(16,16);
    definition[4]=119; definition[5]=1; /* all 375 real-shape records, no matching mask */
    expect_name(2,0x111,1,"model/pack/em111.pac"); /* generic manager does not apply battle override */
    expect_name(0x10002,0x12,0,"model/enemy/em012.AMD");
    expect_name(3,0x123,1,"model/persona/ps123.AMD");
    expect_name(4,0xff01,1,"model/field/fc_255_01.AMD");
    expect_name(5,1001,1,"model/npc/n1001_0.AMD");
    expect_name(5,0xc50,0,"model/npc2/n3152_0.AMD");
    char out[256],error[256];
    unsigned before_opens=vfs_opens;
    strcpy(out,"untouched");
    if (!setjmp(failure)) { p4_golden_game_model_path(0x10001,1,1,out); assert(0); }
    assert(strstr(refused,"pending:M11m-model-mode-current-encounter")==refused);
    assert(strstr(refused,"pending:M11m-costume-calendar-state"));
    assert(strstr(refused,"pending:M11m-flag1438-Steam-writer-BBV"));
    assert(vfs_opens==before_opens && !strcmp(out,"untouched"));
    assert(p4_golden_game_model_name(1,1,NULL,NULL,0,1,out,sizeof out,error,sizeof error));
    assert(strstr(error,"pending:M11m-costume-calendar-state"));
    P4GoldenModelSelectors s={0}; s.character_ready=1; s.costume=3;
    assert(!p4_golden_game_model_name(1,7,&s,NULL,0,1,out,sizeof out,error,sizeof error));
    assert(!strcmp(out,"model/pack/bc007_c3.pac"));
    s.hero_special=1;
    assert(!p4_golden_game_model_name(1,1,&s,NULL,0,0,out,sizeof out,error,sizeof error));
    assert(!strcmp(out,"model/player/bc001_cff.AMD"));
    definition[8]=0xe9; definition[9]=3; definition[10]=1;
    assert(p4_golden_game_model_name(5,1001,NULL,definition,sizeof definition,0,out,sizeof out,error,sizeof error));
    assert(strstr(error,"pending:M11m-costume-calendar-state"));
    s.npc_has_f0=1; s.npc_f0=0;
    assert(!p4_golden_game_model_name(5,1001,&s,definition,sizeof definition,0,out,sizeof out,error,sizeof error));
    assert(!strcmp(out,"model/npc/n1001_1.AMD"));
    memset(definition+8,0,4);
    assert(p4_golden_game_model_path(3,0x12,1,out)==1 && !strcmp(out,"model/persona/ps012.AMD"));
    assert(p4_golden_game_model_path(5,1001,0,out)==1 && !strcmp(out,"model/npc/n1001_0.AMD"));
    void *a=p4t_galloc(0x310,16), *b=p4t_galloc(0x310,16), *c=p4t_galloc(0x310,16);
    p4_golden_game_model_begin(a,"model/enemy/em001.AMD");
    assert(!strcmp(loaded_path,"model/enemy/em001.AMD"));
    assert(!p4_golden_game_model_poll(a) && !clump_word(a));
    uint32_t auxiliary=P4_H2G(p4t_galloc(0x48,16));
    memcpy((uint8_t *)b+0x30c,&auxiliary,4);
    p4_golden_game_model_begin(b,"model/persona/ps012.AMD");
    p4_golden_game_model_release(b); assert(cancels==1 && destroys==1 && auxiliary_frees==1);
    frame(); assert(p4_golden_game_model_poll(a)==1 && clump_word(a)==P4_H2G(clumps[0]));
    p4_golden_game_model_copy(a,c);
    assert(clones==1 && clump_word(c)!=clump_word(a));
    p4_golden_game_model_release(a); assert(p4_golden_game_model_poll(c)==1);
    refused[0]=0;
    if (!setjmp(failure)) { p4_golden_game_model_attachment_refuse(c); assert(0); }
    assert(strstr(refused,"pending:U09"));
    if (!setjmp(failure)) { p4_golden_game_model_animation_refuse(c); assert(0); }
    assert(strstr(refused,"pending:U08"));
    p4_golden_game_model_release(c); assert(destroys==3);
    p4_golden_game_model_release(c); assert(destroys==3); /* no double destruction */
    mode=P4_GAME_MODE_PS2;
    unsigned before=loads; p4_golden_game_model_begin(a,"never-read"); assert(loads==before);
    puts("Golden production model selectors/cache/publication/lifetime vectors passed");
    return 0;
}
