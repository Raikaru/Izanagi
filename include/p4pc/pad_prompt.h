/* What a button looks like to the player right now (Golden's native screens draw their button prompts from it). */
#ifndef P4PC_PAD_PROMPT_H
#define P4PC_PAD_PROMPT_H
#include <stdint.h>
typedef struct P4PadPrompt {
    int gamepad;     /* 1 when the last input came from a gamepad (or touch controls), 0 from the keyboard */
    int button;      /* the SDL_GamepadButton bound to it (SOUTH 0, EAST 1, WEST 2, NORTH 3, ...), -1 when none */
    int space;       /* the keyboard key is Space */
    char key[16];    /* the keyboard key's name, upper-cased ("C", "RETURN"), empty when unbound */
} P4PadPrompt;
/* `bit` is a P4PC_PAD_* button (src/platform/pad/pad_sdl.h). */
int p4pc_pad_prompt(uint16_t bit, P4PadPrompt *out);
#endif
