/* The in-game Config's RETROACHIEVEMENTS page (docs/platform/retroachievements.md, "In the game's Config"): the status, the Casual note, the on/off switch, the sign-in
 * boxes (user name and password typed with the controller), Sign In / Sign Out, the list of achievements by group, and the RetroAchievements credit. Built on the
 * registered-page interface (include/p4pc/settings_pages.h), so the game's own Config draws and navigates it. Game thread only. */
#ifndef P4PC_PLATFORM_RA_P4RA_PAGE_H
#define P4PC_PLATFORM_RA_P4RA_PAGE_H

/* Registers the page, its sub pages (user name, password, achievements) and one root row, RETROACHIEVEMENTS. Once; 0, or -1. */
int p4ra_page_register(void);
/* For the unit test: forgets everything registered and the typed text. */
void p4ra_page_unregister_for_test(void);

#endif
