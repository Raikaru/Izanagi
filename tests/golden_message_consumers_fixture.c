#include "p4pc/game_items.h"
#include "p4pc/game_items_native.h"
#include "p4pc/game_skills_native.h"
#include "p4pc/game_text_native.h"
#include "p4pc/golden_message_native.h"
#include "p4pc/game_mode.h"
#include "p4pc/guest.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <setjmp.h>
#include <string.h>
typedef int32_t s32;
typedef uint32_t u32;
typedef int16_t s16;
typedef float f32;
typedef uint8_t u8;
static P4GameMode mode;
static unsigned count=608,draws,skill_streams,item_streams,queued,bank_indices;
static unsigned direct_item_draws,direct_item_pairs;
static jmp_buf escape;
static char reason[256];
static int32_t selected;
static uint32_t expected;
s32 D_0063F2C8[1]={7};
s32 D_0063F2C0[1]={7},D_0063F2B0[8],D_0063F2F0[6],D_0063F310[9];
uint8_t *p4_guest_base;
P4GameMode p4_game_mode(void) { return mode; }
uint32_t p4_h2g_slow(const void *p) { (void)p; abort(); }
int p4_guest_asset_buffer_contains(const void *p,size_t n) { (void)p; (void)n; abort(); }
_Noreturn void p4_package_boot_runtime_failed(const char *message)
{ snprintf(reason,sizeof reason,"%s",message); longjmp(escape,1); }
/* the camp's help queue hook of overrides/002bc4b0.c: none outside the Golden camp's Show Info card */
u8 *p4_golden_camp_help_queue(void) { return NULL; }
s32 itfMesWindowQueueEntry(f32 x, f32 y, f32 scale, s32 color, s32 slot, s32 effect, s32 flags, s32 handle, s32 record, u8 *queue)
{ (void)x; (void)y; (void)scale; (void)color; (void)slot; (void)effect; (void)flags; (void)handle; (void)record; (void)queue; abort(); }
s32 itfMesWindowRecordCount(s32 handle) { assert(handle==7); return (s32)count; }
s32 itfMesWindowDrawEntry(float x,float y,float depth,s32 color,s32 font,s32 effect,s32 flags,s32 handle,s32 id)
{
    assert(x==10 && y==20 && depth==19 && color==123 && font==1 && effect==8 && flags==1 && handle==7);
    ++draws; selected=id; return 0;
}
uint32_t p4_game_skill_description(uint32_t id) { assert(id==expected); ++skill_streams; return 99; }
static _Noreturn void source_refuse(uint32_t id,const char *kind,int error)
{ (void)id; (void)kind; (void)error; abort(); }
void p4_game_tables_text_draw(uint32_t stream,float x,float y,float depth,uint32_t color,uint32_t style,uint32_t effect,uint32_t flags,uint32_t multiline)
{
    assert((stream==99 || stream==88) && x==10 && y==20 && depth==19 && color==123 && style==1 && effect==8 && flags==1 && multiline==1);
    if(stream==88) ++direct_item_draws; else ++draws;
}
uint32_t p4_game_tables_items_native_description(uint32_t id) { assert(id==expected); ++item_streams; return 88; }
int p4_game_tables_items_native_registry_description(uint32_t id)
{ return p4_game_tables_items_native_id_is_new(id) && (mode!=P4_GAME_MODE_GOLDEN || id>=2560u); }
int64_t datItemBankOffset(int16_t id) { assert((uint16_t)id==expected); ++bank_indices; return id+3; }
void fclMesWindowDraw(int32_t index,int32_t color,int32_t font,int32_t effect,int32_t table,int32_t list,float x,float y,float depth)
{ assert(index==(int32_t)expected+3 && color==123 && font==1 && effect==8 && table==4 && list==2 && x==10 && y==20 && depth==19); ++queued; }
void p4_game_tables_text_queue(uint32_t stream,float x,float y,float depth,uint32_t color,uint32_t style,uint32_t effect,uint32_t flags,uint32_t multiline,uint32_t queue)
{ assert(stream==88 && x==10 && y==20 && depth==19 && color==123 && style==1 && effect==8 && flags==1 && multiline==1 && queue==0x00793ee0); ++queued; }
void p4_game_tables_text_draw_pair(uint32_t stream,float x,float y,float depth,uint32_t color,uint32_t style,uint32_t effect,uint32_t flags,uint32_t multiline,int32_t bank,int32_t record)
{ assert(stream==88 && x==10 && y==20 && depth==19 && color==123 && style==1 && effect==8 && flags==1 && multiline==1 && bank==7 && record==3); ++direct_item_pairs; }
static uint32_t item_flags_value,item_kind_value;
static int32_t item_count_value;
int32_t datItemCount(int16_t id) { (void)id; return item_count_value; }
uint32_t datEntryGetFlags(int16_t id) { (void)id; return item_flags_value; }
uint32_t datEntryGetKind(int16_t id) { (void)id; return item_kind_value; }
static unsigned golden_pairs;
int32_t itfMesWindowDrawPair(float x,float y,float depth,int32_t color,int32_t font,int32_t effect,int32_t flags,int32_t bank,int32_t record,int32_t second_bank,int32_t second_record)
{ assert(x==10 && y==20 && depth==19 && color==123 && font==1 && effect==8 && flags==1 && bank==7 && second_bank==7); (void)record; (void)second_record; ++golden_pairs; return 0; }
/*@@CONSUMERS@@*/
int main(void)
{
    mode=P4_GAME_MODE_PS2;
    itfMesWindowDrawDefaultEntry(10,20,19,123,1,8,608);
    assert(draws==1 && selected==608);
    expected=576;
    assert(p4_game_skill_draw_description(expected,10,20,19,123,1,8,1)==1 && skill_streams==1 && draws==2);
    expected=2000;
    p4_game_tables_items_queue_description((int16_t)expected,123,1,8,4,2,10,20,19);
    assert(queued==1 && item_streams==1 && !bank_indices);
    mode=P4_GAME_MODE_GOLDEN;
    for(uint32_t id=0;id<624;++id) {
        unsigned before=draws;
        uint32_t raw=id<440?id:id<576?id+32:id<608?id-136:id;
        assert(!p4_game_skill_draw_description(id,10,20,19,123,1,8,1));
        itfMesWindowDrawDefaultEntry(10,20,19,123,1,8,(int32_t)id);
        assert(draws==before+(raw<608));
        if(raw<608) assert(selected==(int32_t)raw);
    }
    assert(skill_streams==1);
    unsigned before=draws; count=0;
    itfMesWindowDrawDefaultEntry(10,20,19,123,1,8,0); assert(draws==before);
    expected=10; p4_game_tables_items_queue_description((int16_t)expected,123,1,8,4,2,10,20,19);
    expected=2000; p4_game_tables_items_queue_description((int16_t)expected,123,1,8,4,2,10,20,19);
    assert(queued==3 && item_streams==1 && bank_indices==2);
    mode=P4_GAME_MODE_PS2; count=608; expected=2000;
    fclMesWindowDrawItemEntry(10,20,19,123,1,8,1,0,2000);
    fclMesWindowDrawItemEntry(10,20,19,123,1,8,1,1,(3<<16)|2000);
    fclMesWindowDrawItemCategory(19,2000,10,20,123,1,8);
    assert(direct_item_draws==2 && direct_item_pairs==1 && item_streams==4);
    /* Golden: the item help consumers no longer refuse an unbound bank; they draw the retail bank/offset selection of Golden's own help banks (handle 7 here),
     * never the mod-authored description stream, and a record the bank does not hold (or a Golden-only item kind) is no draw. */
    mode=P4_GAME_MODE_GOLDEN;
    for(unsigned i=0;i<8;++i) D_0063F2B0[i]=7;
    { static const s32 selectors[6]={0,1,2,3,5,6}; static const s32 kinds[9]={0,1,2,3,4,5,6,7,0}; memcpy(D_0063F2F0,selectors,sizeof selectors); memcpy(D_0063F310,kinds,sizeof kinds); }
    {
        const unsigned streams=item_streams,pairs=direct_item_pairs,direct=direct_item_draws,before_queued=queued;
        unsigned before;
        count=608;
        /* the category detail: Golden's help kinds 0..5 draw record id + 3 (the stub's bank offset); the Golden-only kinds 6..9 and a record past the bank do not */
        for(expected=10;expected<=2000;expected+=1990)
            for(item_kind_value=0;item_kind_value<10;++item_kind_value) {
                before=draws;
                fclMesWindowDrawItemCategory(19,(int16_t)expected,10,20,123,1,8);
                const int drawn=item_kind_value<6 && expected+3<count;
                assert(draws==before+(unsigned)drawn);
                if(drawn) assert(selected==(int32_t)expected+3);
            }
        /* the entry: kind 0 selects the bank by the row's category (6 and above, and an item id of 0x400 and above that reaches no record, are no draw) */
        expected=10; item_kind_value=0;
        for(item_flags_value=0;item_flags_value<9;++item_flags_value) {
            before=draws;
            fclMesWindowDrawItemEntry(10,20,19,123,1,8,1,0,10);
            assert(draws==before+(item_flags_value<6));
            if(item_flags_value<6) assert(selected==13);
        }
        expected=2000; before=draws; item_flags_value=0;
        fclMesWindowDrawItemEntry(10,20,19,123,1,8,1,0,2000);
        assert(draws==before);
        /* kinds 3..8 draw the record itself from their entry table; 9 and above are no draw; the record equal to the count is one past the bank end */
        for(int kind=3;kind<11;++kind) {
            before=draws;
            fclMesWindowDrawItemEntry(10,20,19,123,1,8,1,kind,10);
            assert(draws==before+(kind<9));
            if(kind<9) assert(selected==10);
        }
        before=draws; fclMesWindowDrawItemEntry(10,20,19,123,1,8,1,3,608); assert(draws==before);
        /* the item + level pairs (kind 1: the level in the high half; kind 2: the quantity) */
        expected=10; item_flags_value=0; item_count_value=10;
        for(int kind=1;kind<3;++kind) {
            const unsigned before_pairs=golden_pairs;
            fclMesWindowDrawItemEntry(10,20,19,123,1,8,1,kind,kind==1?(3<<16)|10:10);
            assert(golden_pairs==before_pairs+1);
            item_flags_value=6;
            fclMesWindowDrawItemEntry(10,20,19,123,1,8,1,kind,kind==1?(3<<16)|10:10);
            assert(golden_pairs==before_pairs+1);
            item_flags_value=0;
        }
        { const unsigned before_pairs=golden_pairs; fclMesWindowDrawItemEntry(10,20,19,123,1,8,1,1,(608<<16)|10); assert(golden_pairs==before_pairs); }
        /* none of it reaches the mod-authored descriptions or the unbound refusal */
        assert(item_streams==streams && direct_item_pairs==pairs && direct_item_draws==direct && queued==before_queued);
        /* an item a mod added above Golden's own range (mod_ids.h) is the exception: its registry description draws */
        expected=3000; item_kind_value=0; item_flags_value=0;
        fclMesWindowDrawItemEntry(10,20,19,123,1,8,1,0,3000);
        assert(direct_item_draws==direct+1 && item_streams==streams+1);
    }
    puts("golden_message_consumers: passed"); return 0;
}
