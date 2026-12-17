/* The Golden AI's equipment view: a Golden-owned row from the raw 68-byte table, a row a mod added above Golden's 2560 rows from the
 * mod item registry (the worn mod item that used to abort the first Golden enemy action). Synthetic rows, no retail bytes. */
#include "../src/platform/golden/golden_ai_item.h"
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x); return 1; } } while (0)
enum { ROWS=2560 };
static uint8_t raw[ROWS*68];
int main(void)
{
    P4GoldenDomainMap map; const P4GoldenDomainShape shape={624,472,368,2560,256};
    CHECK(!p4_golden_domain_map_build(&map,&shape,NULL,0));
    uint32_t port=0; int expanded=0;
    CHECK(!p4_golden_domain_to_port(&map,P4_GOLDEN_DOMAIN_SKILL,601,&port,&expanded));
    uint8_t *own=raw+2000*68;
    own[0x24]=0x59; own[0x25]=0x02; own[0x28]=0x34; own[0x29]=0x12; own[0x2c]=0x03;   /* granted skill 0x259, effect 0x1234, element 3 */
    P4GoldenAiItem item={9,9,9};
    CHECK(!p4_golden_ai_item_view(&map,raw,sizeof raw,NULL,2000,&item));
    CHECK(item.granted_skill==0x259 && item.effect==0x1234 && item.element==3);
    CHECK(!p4_golden_ai_item_view(&map,raw,sizeof raw,NULL,0,&item) && !item.granted_skill && !item.effect);
    CHECK(!p4_golden_ai_item_view(&map,raw,sizeof raw,NULL,ROWS-1,&item));
    /* A row a mod added: id 2730 (declared 1706 + 1024), no raw row, the registry's fields. */
    P4ItemRow added={.value=77,.element=5};
    item=(P4GoldenAiItem){9,9,9};
    CHECK(!p4_golden_ai_item_view(&map,raw,sizeof raw,&added,2730,&item));
    CHECK(item.granted_skill==0 && item.effect==77 && item.element==5);
    /* Its granted skill is a port id and reaches the AI as Golden's id. */
    uint32_t golden=0;
    CHECK(!p4_golden_domain_from_port(&map,P4_GOLDEN_DOMAIN_SKILL,port,&golden) && golden==601);
    added.granted_skill=port;
    CHECK(!p4_golden_ai_item_view(&map,raw,sizeof raw,&added,2560,&item) && item.granted_skill==601 && item.effect==77);
    /* A port skill Golden does not carry refuses the row, and so does an id past 2560 with no registry row. */
    added.granted_skill=0xfffff;
    CHECK(p4_golden_ai_item_view(&map,raw,sizeof raw,&added,2731,&item)==-1);
    CHECK(p4_golden_ai_item_view(&map,raw,sizeof raw,NULL,2730,&item)==-1);
    CHECK(p4_golden_ai_item_view(&map,raw,sizeof raw,NULL,65535,&item)==-1);
    /* A raw table shorter than the id's row is refused, not read past its end. */
    CHECK(p4_golden_ai_item_view(&map,raw,2000*68+0x2e,NULL,2000,&item)==-1);
    CHECK(p4_golden_ai_item_view(&map,NULL,0,NULL,5,&item)==-1);
    puts("golden_ai_item ok");
    return 0;
}
