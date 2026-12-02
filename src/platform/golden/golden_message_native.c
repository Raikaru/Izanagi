#include "p4pc/golden_message_native.h"
#include "p4pc/golden_message_runtime.h"
#include "p4pc/golden_domains.h"
#include "p4pc/game_mode.h"
#include "p4pc/guest.h"
#include "p4pc/package_boot.h"
#include <stdio.h>

static _Noreturn void refuse(const char *id,const char *consumer,uint32_t message_id,
    const P4GoldenMessageRefusal *detail)
{
    char reason[256];
    snprintf(reason,sizeof reason,"%s consumer=%s message=%u page=%u code=%04X open=%s",
        id,consumer?consumer:"unbound",message_id,detail?(unsigned)detail->page:0,
        detail?(unsigned)detail->token.code:0,detail && detail->open?detail->open:"binding");
    p4_package_boot_runtime_failed(reason);
}
static void open_record(const void *record,P4GoldenMessage *out,const char *consumer,uint32_t id)
{
    if(!p4_guest_asset_buffer_contains(record,32))
        refuse("message.header-span",consumer,id,NULL);
    const uint32_t address=P4_H2G(record);
    const uint8_t *bytes=record;
    const uint32_t size=(uint32_t)bytes[4]|(uint32_t)bytes[5]<<8|(uint32_t)bytes[6]<<16|(uint32_t)bytes[7]<<24;
    if(size<32 || !p4_guest_asset_buffer_contains(record,size))
        refuse("message.declared-span",consumer,id,NULL);
    const char *error=p4_golden_message_open_guest(bytes,size,address,out);
    if(error) refuse(error,consumer,id,NULL);
}
static int require(const P4GoldenMessage *message,uint32_t id,const char *consumer)
{
    P4GoldenMessageRefusal detail;
    const char *error=p4_golden_message_runtime_preflight(message,id,&detail);
    if(error) refuse(error,consumer,id,&detail);
    P4GoldenDialog dialog;
    error=p4_golden_message_dialog(message,id,&dialog);
    if(error) refuse(error,consumer,id,NULL);
    if(!dialog.count) return 0;
    /* These are independent committed OPEN contracts, not fallback layouts. */
    if(dialog.kind) refuse("pending:BMD-Q0-native-window",consumer,id,NULL);
    refuse("pending:BMD-T0-native-font-binding",consumer,id,NULL);
}
int p4_golden_message_native_require(const void *record,int32_t id,const char *consumer)
{
    if(p4_game_mode()!=P4_GAME_MODE_GOLDEN) return 0;
    if(id<0) refuse("message.dialog-index",consumer,(uint32_t)id,NULL);
    P4GoldenMessage message;
    open_record(record,&message,consumer,(uint32_t)id);
    return require(&message,(uint32_t)id,consumer);
}
int p4_golden_message_native_row_require(const void *record,const void *dialog,const char *consumer)
{
    if(p4_game_mode()!=P4_GAME_MODE_GOLDEN) return 0;
    P4GoldenMessage message;
    open_record(record,&message,consumer,UINT32_MAX);
    for(uint32_t id=0;id<message.dialogs;++id) {
        P4GoldenDialog view;
        const char *error=p4_golden_message_dialog(&message,id,&view);
        if(error) refuse(error,consumer,id,NULL);
        if(view.label==dialog) return require(&message,id,consumer);
    }
    refuse("message.dialog-owner",consumer,UINT32_MAX,NULL);
}
int32_t p4_golden_skill_help_index(uint32_t port_skill,uint32_t dialog_count)
{
    if(p4_game_mode()!=P4_GAME_MODE_GOLDEN) return (int32_t)port_skill;
    static P4GoldenDomainMap map;
    if(!map.shape.skills) {
        const P4GoldenDomainShape shape={624,472,368,2560,256};
        if(p4_golden_domain_map_build(&map,&shape,NULL,0))
            refuse("message.skill-domain","skill-help",port_skill,NULL);
    }
    uint32_t id;
    if(p4_golden_domain_from_port(&map,P4_GOLDEN_DOMAIN_SKILL,port_skill,&id))
        refuse("message.skill-index","skill-help",port_skill,NULL);
    return id<dialog_count?(int32_t)id:-1;
}
void p4_golden_font_native_require(const char *consumer)
{
    if(p4_game_mode()!=P4_GAME_MODE_GOLDEN) return;
    /* The PS2-shaped adapter font (golden_to_ps2_fnt: 504 glyphs, 32 x 32, the PS2 0x200-byte cells) is the font the legacy builder reads, so PS2-authored raw
     * text cannot overrun a glyph buffer. Golden-authored (BMD) text never reaches this guard: its record entries above always refuse (Q0/T0). */
    if(p4_golden_font_adapter_bound()) return;
    refuse("pending:BMD-T0-native-font-binding",consumer,UINT32_MAX,NULL);
}
void p4_golden_message_native_unbound_require(const char *consumer)
{
    if(p4_game_mode()!=P4_GAME_MODE_GOLDEN) return;
    refuse("pending:BMD-Q0-native-window",consumer,UINT32_MAX,NULL);
}
