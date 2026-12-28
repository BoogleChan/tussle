#ifndef MU_WIN_SHOW_H
#define MU_WIN_SHOW_H
/* The win on the room's select: a warm light and confetti in the winner's door, a dark light in the losers', the
 * game's own Success! and Failure over them, the crowd's cheer. First made for the end of a set (docs/
 * lobby-design-2026-12-18.md, "Built: set counters, lights and confetti").
 *
 * Every number of it is here and nowhere else: change one and it changes wherever the win is shown.
 *   - The game: mn/mncharsel.c (mu_win_start begins it, mu_sfx_draw draws it): a set's end, and any mode's win.
 *   - The menu mockups: tools/melee_mockup/win_show.py reads these lines, win_show.js draws from them (Ironman's).
 * For the script: one #define a value, plain numbers or braces of them, no arithmetic.
 * Frames are 60 a second, counted from the win's start (1). Places are the door's own pixels: MU_WIN_DOOR_W across,
 * y down from its top. */

/* ---- when */
#define MU_WIN_POP 10            /* a set's last star pops in */
#define MU_WIN_LIGHT_IN0 14
#define MU_WIN_LIGHT_IN1 29
#define MU_WIN_WORD_IN 29        /* the words show, at their largest... */
#define MU_WIN_WORD_LAND 35      /* ...and land (the cheer)... */
#define MU_WIN_WORD_BACK 38      /* ...spring back... */
#define MU_WIN_WORD_REST 41      /* ...and rest */
#define MU_WIN_DRAIN 350         /* a set's stars empty */
#define MU_WIN_WORD_OUT0 403
#define MU_WIN_WORD_OUT1 413
#define MU_WIN_LIGHT_OUT0 412
#define MU_WIN_LIGHT_OUT1 446
#define MU_WIN_END 450
#define MU_WIN_CHEER 0x144       /* the crowd's biggest cheer, an event's Success! (lbAudioAx_8002411C) */

/* ---- the words: Success! and Failure */
#define MU_WIN_ZOOM_IN 2.2f      /* their size as they show, land and spring back; 1 at rest */
#define MU_WIN_ZOOM_LAND 0.93f
#define MU_WIN_ZOOM_BACK 1.03f
#define MU_WIN_WORD_W { 184.0f, 168.0f }    /* their width at rest */
#define MU_WIN_WORD_Y { 109.5f, 108.5f }    /* their middle */

/* ---- the lights: an ellipse over the door (middle x, y, radii x, y, as parts of it), its colours outward */
#define MU_WIN_DOOR_W 201.0f
#define MU_WIN_LIT_AT { 0.5f, 0.40f, 0.68f, 0.52f }     /* the winner's, added on */
#define MU_WIN_LIT { { 0.0f, 255, 240, 195, 153 }, { 0.58f, 255, 226, 150, 51 }, { 0.82f, 255, 220, 140, 0 } }
#define MU_WIN_DARK_AT { 0.5f, 0.42f, 0.72f, 0.58f }    /* the losers', laid over */
#define MU_WIN_DARK { { 0.0f, 10, 12, 40, 150 }, { 0.68f, 6, 8, 26, 210 }, { 1.0f, 4, 4, 12, 236 } }

/* ---- the confetti, inside the winner's door */
#define MU_WIN_FALL 108          /* frames a piece takes down the door */
#define MU_WIN_EVERY 2           /* frames from one piece to the next */
#define MU_WIN_SWAY 14           /* to each side, at most */
#define MU_WIN_SPIN 6.9813f      /* turned on the way down (400 degrees) */
#define MU_WIN_FLIP 9.0757f      /* flipped on the way down (520 degrees) */
#define MU_WIN_PIECE { 3.0f, 4.5f }         /* half its width and height */
#define MU_WIN_COLOURS { { 0xE8, 0x40, 0x2E, 0xFF }, { 0xF2, 0xC4, 0x18, 0xFF }, { 0x2F, 0x6F, 0xFF, 0xFF }, { 0x2B, 0xB2, 0x4C, 0xFF }, { 0xF4, 0xF4, 0xF4, 0xFF }, { 0xE8, 0x5F, 0xB0, 0xFF } }

#endif
