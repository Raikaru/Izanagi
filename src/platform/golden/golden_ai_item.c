#include "golden_ai_item.h"
#define GOLDEN_ITEM_ROWS 2560u
#define ROW_SIZE 68u
static uint16_t half(const uint8_t *p) { return (uint16_t)(p[0]|(uint16_t)p[1]<<8); }
static uint32_t word(const uint8_t *p) { return (uint32_t)half(p)|(uint32_t)half(p+2)<<16; }
int p4_golden_ai_item_view(const P4GoldenDomainMap *map,const uint8_t *raw,size_t size,const P4ItemRow *added,
    uint16_t id,P4GoldenAiItem *out)
{
    if(id>=GOLDEN_ITEM_ROWS) {
        uint32_t granted=0;
        if(!added) return -1;
        if(added->granted_skill &&
            p4_golden_domain_from_port(map,P4_GOLDEN_DOMAIN_SKILL,added->granted_skill,&granted)) return -1;
        *out=(P4GoldenAiItem){granted,added->value,added->element};
        return 0;
    }
    if(!raw || ((size_t)id+1)*ROW_SIZE>size) return -1;
    const uint8_t *item=raw+(size_t)id*ROW_SIZE;
    *out=(P4GoldenAiItem){word(item+0x24),half(item+0x28),half(item+0x2c)};
    return 0;
}
