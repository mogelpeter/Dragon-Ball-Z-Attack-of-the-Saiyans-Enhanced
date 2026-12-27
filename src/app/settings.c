/* settings.ini / controls.ini reader and writer. GPL-3.0-or-later. */
#include "settings.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

Settings g_set;
static char ini_path[600], ctl_path[600];

static void defaults(void) {
    memset(&g_set, 0, sizeof g_set);
    g_set.layout = LAYOUT_STACKED; g_set.window_scale = 2; g_set.integer_scaling = 0; g_set.smooth = 0;
    g_set.volume = 100; g_set.audio_latency_ms = 0; g_set.pause_unfocused = 0; g_set.show_fps = 1; g_set.save_slot = 1; g_set.snap_slot = 1; g_set.snap_auto = 5; g_set.language = 1; g_set.update_check = 1; g_set.res3d = 1; g_set.hd_text = 0; g_set.wide_corner = 1; g_set.wide_size = 33; g_set.wide_opacity = 100; g_set.wide_autohide = 0;
}

static char *trim(char *s) {
    while (*s == ' ' || *s == '\t') s++;
    char *e = s + strlen(s); while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
    return s;
}

void settings_load(const char *dir) {
    defaults();
    snprintf(ini_path, sizeof ini_path, "%s/settings.ini", dir);
    FILE *f = fopen(ini_path, "r"); if (!f) return;
    char line[1700];
    while (fgets(line, sizeof line, f)) {
        char *t = trim(line); if (!*t || *t == '#') continue;
        char *eq = strchr(t, '='); if (!eq) continue;
        *eq = 0; char *k = trim(t), *v = trim(eq + 1); int n = atoi(v);
        if (!strcmp(k, "layout")) g_set.layout = !strcmp(v, "side_by_side") ? LAYOUT_SIDE : !strcmp(v, "widescreen") ? LAYOUT_WIDE : LAYOUT_STACKED;
        else if (!strcmp(k, "window_scale")) g_set.window_scale = n < 1 ? 1 : n > 8 ? 8 : n;
        else if (!strcmp(k, "integer_scaling")) g_set.integer_scaling = n != 0;
        else if (!strcmp(k, "smooth")) g_set.smooth = n != 0;
        else if (!strcmp(k, "fullscreen")) g_set.fullscreen = n != 0;
        else if (!strcmp(k, "swap_screens")) g_set.swap_screens = n != 0;
        else if (!strcmp(k, "volume")) g_set.volume = n < 0 ? 0 : n > 100 ? 100 : n;
        else if (!strcmp(k, "mute")) g_set.mute = n != 0;
        else if (!strcmp(k, "show_fps")) g_set.show_fps = n != 0;
        else if (!strcmp(k, "pause_unfocused")) g_set.pause_unfocused = n != 0;
        else if (!strcmp(k, "wide_corner")) g_set.wide_corner = n < 0 ? 0 : n > 3 ? 3 : n;
        else if (!strcmp(k, "wide_size")) g_set.wide_size = n < 15 ? 15 : n > 60 ? 60 : n;
        else if (!strcmp(k, "wide_opacity")) g_set.wide_opacity = n < 10 ? 10 : n > 100 ? 100 : n;
        else if (!strcmp(k, "wide_autohide")) g_set.wide_autohide = n != 0;
        else if (!strcmp(k, "res3d")) g_set.res3d = n >= 8 ? 8 : n >= 4 ? 4 : n >= 2 ? 2 : 1;
        else if (!strcmp(k, "hd_text")) g_set.hd_text = n != 0;
        else if (!strcmp(k, "audio_latency_ms")) g_set.audio_latency_ms = n <= 0 ? 0 : n < 30 ? 30 : n > 400 ? 400 : n;
        else if (!strcmp(k, "tex_smooth")) { }   /* smooth textures are switched off for now; old settings files still have the key */
        else if (!strcmp(k, "save_slot")) g_set.save_slot = n < 1 ? 1 : n > 5 ? 5 : n;
        else if (!strcmp(k, "language")) { static const char *const ln[6] = { "", "english", "french", "german", "italian", "spanish" }; for (int i = 1; i <= 5; i++) if (!SDL_strcasecmp(v, ln[i])) g_set.language = i; }
        else if (!strcmp(k, "update_check")) g_set.update_check = n != 0;
        else if (!strcmp(k, "snap_slot")) g_set.snap_slot = n < 1 ? 1 : n > 8 ? 8 : n;
        else if (!strcmp(k, "snap_auto")) g_set.snap_auto = n <= 0 ? 0 : n > 120 ? 120 : n;
        else if (!strcmp(k, "mods_given")) snprintf(g_set.mods_given, sizeof g_set.mods_given, "%s", v);
        else if (!strcmp(k, "mods_off")) snprintf(g_set.mods_off, sizeof g_set.mods_off, "%s", v);
        else if (!strcmp(k, "rom")) snprintf(g_set.rom, sizeof g_set.rom, "%s", v);
    }
    fclose(f);
}

void settings_save(void) {
    if (!ini_path[0]) return;
    FILE *f = fopen(ini_path, "w"); if (!f) return;
    fprintf(f, "# Dragon Ball Z - Attack of the Saiyans Enhanced: settings. The game saves this when you change something in the menu.\n");
    fprintf(f, "# layout: stacked, side_by_side or widescreen (F2)\nlayout = %s\n", g_set.layout == LAYOUT_SIDE ? "side_by_side" : g_set.layout == LAYOUT_WIDE ? "widescreen" : "stacked");
    fprintf(f, "# widescreen layout: the small screen's corner (0 bottom left, 1 bottom right, 2 top left, 3 top right), its width in %% of the big screen, opacity %%, fade out when the mouse rests (0/1)\nwide_corner = %d\nwide_size = %d\nwide_opacity = %d\nwide_autohide = %d\n", g_set.wide_corner, g_set.wide_size, g_set.wide_opacity, g_set.wide_autohide);
    fprintf(f, "# window size: 1 to 8 times the DS screens (F3)\nwindow_scale = %d\n", g_set.window_scale);
    fprintf(f, "# only whole-number zoom steps (sharp pixels, black borders): 0 or 1\ninteger_scaling = %d\n", g_set.integer_scaling);
    fprintf(f, "# smooth (filtered) scaling instead of crisp pixels: 0 or 1\nsmooth = %d\n", g_set.smooth);
    fprintf(f, "# start in fullscreen (F11): 0 or 1\nfullscreen = %d\n", g_set.fullscreen);
    fprintf(f, "# the screens trade places (F9): 0 or 1\nswap_screens = %d\n", g_set.swap_screens);
    fprintf(f, "# volume 0 to 100, and mute \nvolume = %d\nmute = %d\n", g_set.volume, g_set.mute);
    fprintf(f, "# show the frame rate in the window title: 0 or 1\nshow_fps = %d\n", g_set.show_fps);
    fprintf(f, "# pause while the window is in the background: 0 or 1\npause_unfocused = %d\n", g_set.pause_unfocused);
    fprintf(f, "# Enhanced mode: 3D resolution 1 (classic), 2, 4 or 8 times the DS\nres3d = %d\n", g_set.res3d);
    fprintf(f, "# HD text: redraw the game's letters at hi-res with a system TrueType font (0/1)\nhd_text = %d\n", g_set.hd_text);
    fprintf(f, "# audio kept ahead of the sound card in ms: 0 = automatic; raise it (for example 150) if the sound still breaks up\naudio_latency_ms = %d\n", g_set.audio_latency_ms);
    { static const char *const ln[6] = { "", "english", "french", "german", "italian", "spanish" };
      fprintf(f, "# the game's language (European release only, the USA one is English): english, french, german, italian or spanish (Game > Language)\nlanguage = %s\n", ln[g_set.language >= 1 && g_set.language <= 5 ? g_set.language : 1]); }
    fprintf(f, "# look for a new version when the game starts (0/1)\nupdate_check = %d\n", g_set.update_check);
    fprintf(f, "# save slot 1 to 5 (Game > Save slot): each has its own save file\nsave_slot = %d\n", g_set.save_slot);
    fprintf(f, "# snapshots (Game > Snapshots): the quick slot 1 to 8 (F5 takes, F7 loads), and an automatic snapshot every N minutes of play (0 = off)\nsnap_slot = %d\nsnap_auto = %d\n", g_set.snap_slot, g_set.snap_auto);
    fprintf(f, "# mods turned off (folder names in the mods folder, separated by ;), set in Game > Mods\nmods_off = %s\n", g_set.mods_off);
    fprintf(f, "# mods that came with the game and were put into the mods folder once\nmods_given = %s\n", g_set.mods_given);
    fprintf(f, "# path of your ROM; empty = the first .nds in the rom folder next to game\nrom = %s\n", g_set.rom);
    fclose(f);
}

/* ---------------------------------------------------------------- controls ---- */
const char *const k_names[K_COUNT] = { "A", "B", "Select", "Start", "Right", "Left", "Up", "Down", "R", "L", "X", "Y" };
static const SDL_Scancode k_default[K_COUNT] = { SDL_SCANCODE_X, SDL_SCANCODE_Z, SDL_SCANCODE_RSHIFT, SDL_SCANCODE_RETURN, SDL_SCANCODE_RIGHT, SDL_SCANCODE_LEFT,
                                                 SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_W, SDL_SCANCODE_Q, SDL_SCANCODE_S, SDL_SCANCODE_A };
int k_scancode[K_COUNT];
/* gamepad defaults follow the DS layout: the DS A button is the right face button (east), B the bottom one (south) */
static const SDL_GamepadButton pad_default[K_COUNT] = { SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_START,
    SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN,
    SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_WEST };
int k_pad[K_COUNT];

void controls_reset(int i) { k_scancode[i] = k_default[i]; k_pad[i] = pad_default[i]; }

void controls_save(void) {
    if (!ctl_path[0]) return;
    FILE *f = fopen(ctl_path, "w"); if (!f) return;
    fprintf(f, "# Controls (edit here or in the game: Game > Controls... / F1).\n# DS button = keyboard key (SDL names: Return, Right Shift, Left, Q, ...). Mouse = touch screen.\n");
    fprintf(f, "# pad_<button> = gamepad button (SDL names: south, east, west, north, back, start, dpad_up, leftshoulder, ...) or none.\n");
    for (int i = 0; i < K_COUNT; i++) fprintf(f, "%s = %s\n", k_names[i], SDL_GetScancodeName((SDL_Scancode)k_scancode[i]));
    for (int i = 0; i < K_COUNT; i++) fprintf(f, "pad_%s = %s\n", k_names[i], k_pad[i] < 0 ? "none" : SDL_GetGamepadStringForButton((SDL_GamepadButton)k_pad[i]));
    fclose(f);
}

void controls_load(const char *dir) {
    for (int i = 0; i < K_COUNT; i++) controls_reset(i);
    snprintf(ctl_path, sizeof ctl_path, "%s/controls.ini", dir);
    FILE *f = fopen(ctl_path, "r");
    if (!f) { controls_save(); return; }                          /* write the defaults so they can be edited */
    char line[300];
    while (fgets(line, sizeof line, f)) {
        char *t = trim(line); if (!*t || *t == '#') continue;
        char *eq = strchr(t, '='); if (!eq) continue; *eq = 0; char *k = trim(t), *v = trim(eq + 1);
        int pad = !SDL_strncasecmp(k, "pad_", 4); if (pad) k += 4;
        for (int i = 0; i < K_COUNT; i++) if (!SDL_strcasecmp(k, k_names[i])) {
            if (pad) { if (!SDL_strcasecmp(v, "none")) k_pad[i] = -1; else { SDL_GamepadButton b = SDL_GetGamepadButtonFromString(v); if (b != SDL_GAMEPAD_BUTTON_INVALID) k_pad[i] = b; } }
            else { SDL_Scancode sc = SDL_GetScancodeFromName(v); if (sc != SDL_SCANCODE_UNKNOWN) k_scancode[i] = sc; }
        }
    }
    fclose(f);
    controls_save();                                              /* adds the gamepad lines to an older file */
}
