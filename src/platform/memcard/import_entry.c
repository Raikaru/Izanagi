#include "p4pc/save_import.h"
#include "p4pc/save_cards.h"
#include "p4pc/hostpath.h"
#include "p4pc/prefpath.h"
#include "p4pc/os.h"
#include "../config/p4cfg.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int p4save_default_card(char *card,size_t cap) {
    char root[2048]; const char *env=p4_host_getenv("P4PC_SAVE_DIR");
    if(env && *env) {
        if(strlen(env)>=sizeof root) return -1;
        strcpy(root,env);
    } else {
        const char *cfg=p4cfg_path();
        const char *explicit_cfg=p4_host_getenv("P4PC_CONFIG");
        if(!cfg && explicit_cfg && strcmp(explicit_cfg,"none")) cfg=explicit_cfg;
        if(cfg) {
            if(strlen(cfg)>=sizeof root) return -1;
            strcpy(root,cfg); char *a=strrchr(root,'/'),*b=strrchr(root,'\\'); if(!a || (b && b>a)) a=b;
            if(a) a[1]=0; else root[0]=0;
        } else {
            char *pref=p4_pref_path("Persona4"); if(!pref) return -1;
            int n=snprintf(root,sizeof root,"%s",pref); SDL_free(pref); if(n<0 || (size_t)n>=sizeof root) return -1;
        }
        const char *card_name=p4cards_chosen();
        if(card_name[0]) { /* --card NAME, P4PC_CARD or [game] card: cards/<name> beside the settings */
            if(!p4cards_name_valid(card_name) || strlen(root)+6+strlen(card_name)>=sizeof root) return -1;
            char cards[2048]; snprintf(cards,sizeof cards,"%scards",root);
            if(p4_os_extended_path(cards,sizeof cards) || (!p4_os_is_dir_nofollow(cards) && p4_os_mkdir(cards))) return -1;
            strcat(root,"cards/"); strcat(root,card_name);
        } else {
            if(strlen(root)+5>=sizeof root) return -1;
            strcat(root,"save");
        }
    }
    if(p4_os_extended_path(root,sizeof root) || (!p4_os_is_dir_nofollow(root) && p4_os_mkdir(root))) return -1;
    int n=snprintf(card,cap,"%s/mc0",root); return n<0 || (size_t)n>=cap ? -1:0;
}
int p4save_import_cli(int argc,char **argv) {
    if(argc<2 || strcmp(argv[1],"--import-save")) return -1;
    int slot=-1; char card[2048],message[2304];
    if(argc!=3 && argc!=5) { fprintf(stderr,"Usage: p4pc --import-save FILE_OR_FOLDER [--slot N] [--card NAME]\nSlots are zero-based (0..15); --slot explicitly replaces that slot. --card NAME imports into cards/NAME instead of the default card.\n"); return 2; }
    if(argc==5) {
        char *end; long value=strtol(argv[4],&end,10);
        if(strcmp(argv[3],"--slot") || !*argv[4] || *end || value<0 || value>15) { fprintf(stderr,"p4pc: --slot must be 0 through 15\n"); return 2; }
        slot=(int)value;
    }
    if(p4save_default_card(card,sizeof card)) { fprintf(stderr,"p4pc: cannot locate/create save folder\n"); return 1; }
    int rc=p4save_import(argv[2],card,slot,message,sizeof message);
    fprintf(stderr,"p4pc: %s\n",message); return rc?1:0;
}
