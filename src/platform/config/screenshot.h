/* The player's screenshot key (docs/platform/diagnostics.md, docs/platform/input.md): saves the presented frame at the
 * output resolution as a PNG in the screenshots folder beside the settings and saves, and shows a short notice.
 * The capture is an async pixel-pack readback (p4gl_context_screenshot_request), so a frame is not stalled; the PNG is
 * encoded and written on a worker thread. Desktop player runs and Android (the app's screenshots folder, exported by
 * the launcher). A harness sets P4PC_SCREENSHOT_DIR (and optionally P4PC_SCREENSHOT_FRAME=<presented frame>) to drive it. */
#ifndef P4PC_PLATFORM_CONFIG_SCREENSHOT_H
#define P4PC_PLATFORM_CONFIG_SCREENSHOT_H

/* Call once after p4f12_install: hooks the input (keyboard key and gamepad combo) and the end of each update when this
 * is a player run or P4PC_SCREENSHOT_DIR is set; does nothing otherwise. */
void p4_screenshot_install(void);
/* Take a screenshot of the next presented frame (what the hotkey calls). */
void p4_screenshot_request(void);
/* End of each game update (p4dt_update_hook): collect a finished readback, show the notice. */
void p4_screenshot_update(void);
/* The folder screenshots are saved in: <profile>/screenshots (P4PC_SCREENSHOT_DIR overrides it). 0, or -1 when unknown. */
int p4_screenshot_folder(char *out, size_t cap);

#endif
