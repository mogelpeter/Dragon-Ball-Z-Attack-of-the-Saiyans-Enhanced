/* settings.ini / controls.ini: plain text files next to the game, written whenever something changes. GPL-3.0-or-later. */
#pragma once
#include <stdint.h>

enum { LAYOUT_STACKED, LAYOUT_SIDE, LAYOUT_WIDE, LAYOUT_COUNT };

typedef struct {
    int layout;                 /* LAYOUT_* (F2) */
    int window_scale;           /* 1..8 times the DS screens (F3) */
    int integer_scaling;        /* only whole-number zoom steps */
    int smooth;                 /* linear filtering instead of crisp pixels */
    int fullscreen;             /* F11 */
    int swap_screens;           /* F9 */
    int volume;                 /* 0..100 (no audio yet) */
    int mute;
    int show_fps;
    int wide_corner;            /* widescreen: where the small screen sits: 0 bottom left, 1 bottom right, 2 top left, 3 top right */
    int wide_size;              /* its width as % of the big screen: 25, 33, 50 */
    int wide_opacity;           /* 25..100 */
    int wide_autohide;          /* "dynamic": the small screen fades out when the mouse rests */
    int res3d;                  /* 3D resolution: 1 = classic (DS), 2, 4 or 8 times = Enhanced */
    int hd_text;                /* HD text: the game's letters redrawn at hi-res from a TrueType font (Enhanced) */

    int language;               /* 1 English, 2 French, 3 German, 4 Italian, 5 Spanish (EU release only; the game reads it as the DS firmware language) */
    int update_check;           /* look for a new version when the game starts */
    int save_slot;              /* 1..5: which save file (dbz.sav, dbz-slot2.sav ...) */
    int pause_unfocused;        /* pause while the window is in the background */
    int audio_latency_ms;       /* audio kept queued ahead of the sound card; 0 = automatic (about 70-100 ms) */
    int snap_slot;              /* snapshots: the quick slot (F5 / F7), 1..8 */
    int snap_auto;              /* snapshots: an automatic one every this many minutes of play (0 = off) */
    char mods_given[400];       /* the game's own mods already put into the mods folder */
    char mods_off[1024];        /* mods turned off (their folder names, separated by ';'); a new mod is on */
    char rom[520];              /* optional: path of the ROM, otherwise the first .nds in ../rom */
} Settings;
extern Settings g_set;

void settings_load(const char *dir);        /* defaults, then <dir>/settings.ini */
void settings_save(void);

/* ---- controls ---- */
enum { K_A, K_B, K_SELECT, K_START, K_RIGHT, K_LEFT, K_UP, K_DOWN, K_R, K_L, K_X, K_Y, K_COUNT };
extern const char *const k_names[K_COUNT];  /* "A", "B", ... */
extern int k_scancode[K_COUNT];             /* SDL scancode per DS button */
extern int k_pad[K_COUNT];                  /* SDL_GamepadButton per DS button, -1 = none */
void controls_load(const char *dir);        /* defaults, then <dir>/controls.ini */
void controls_save(void);                   /* writes controls.ini (the Controls editor calls this) */
void controls_reset(int i);                 /* back to the default key and pad button of DS button i */
