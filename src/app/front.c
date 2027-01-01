/* SDL3 front end: window with a dark menu bar, layouts, settings, input, frame pacing around the dual-CPU machine. GPL-3.0-or-later.
   usage: dbz [<extracted-dir> <rom.nds> [save-file]]     without arguments it uses the installed layout:
   <game>/data (extracted files), the ROM from settings.ini or the first .nds in <game>/../rom, <game>/dbz.sav. */
#include "machine.h"
#include "cheats.h"
#include "mods.h"
#include "builtin_mods.h"
#include "menu.h"
#include "settings.h"
#include "ui.h"
#include "snapshot.h"
#include "report.h"
#include <SDL3/SDL.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define APP_TITLE "Dragon Ball Z - Attack of the Saiyans Enhanced"
#define APP_VERSION "0.9.0"
#define REPO_SLUG "mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced"
#define REPO_URL "https://github.com/mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced"
#define DISCORD_URL "https://discord.gg/Vb48qwrg9B"

static SDL_AudioStream *astream;
static SDL_Window *win; static SDL_Renderer *ren; static SDL_Texture *tex[2];
static uint32_t fb[2][256 * 192];
static char base[600], datadir[700], rompath[800], savepath[700];
static uint64_t drawn_clock = ~0ull;                           /* machine_clock of the picture in the textures */
static int running = 1, paused, turbo, focused = 1, mouse, was_idle;
static SDL_Gamepad *pad;
static SDL_Texture *texhi[2]; static int texhi_w[2], texhi_h[2];                  /* Enhanced: the hi-res 3D screen */
static int ch_open, ch_sel, ch_top; static int ch_vis[CHEATS_MAX + 1], ch_nvis; static int ch_codes;
static char ch_ini[800];
static int ed_open, ed_row, ed_col, ed_wait, ed_top, ed_all, ed_flash = -1; static char ed_msg[200];   /* Controls editor: row, column (0 key / 1 pad), waiting for a press, "set all" walk, last changed row, message */
static int md_open, md_sel, md_top, md_changed; static char md_dir[700];           /* Mods list; md_changed: a mod was turned on / off (needs a restart) */
static int bk_open, bk_sel, bk_top, bk_n, bk_valid[40]; static char bk_name[40][260];   /* Save backups list */
/* a question inside the window (no pop-up): kind says what the answer does, arg which item */
enum { DL_NONE, DL_RISKY, DL_RESTORE, DL_REFUSED, DL_INFO, DL_MODS, DL_SNAPMODS, DL_SNAPSAVE, DL_SNAPDEL, DL_BUG, DL_SHARE };
static int dl_kind, dl_sel, dl_arg, dl_n; static char dl_title[120], dl_text[1400]; static const char *dl_btn[3];
static const int sizes[6] = { 1, 2, 3, 4, 6, 8 };

static int is_eu(void) { return !memcmp(ram + 0x3FFE00 + 0xC, "BRPP", 4); }
static void fail(const char *msg) { fprintf(stderr, "%s\n", msg); SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, APP_TITLE, msg, win); exit(2); }

static size_t load(const char *dir, const char *name, uint8_t *dst, size_t max) {
    char path[800]; snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "rb"); if (!f) { char m[900]; snprintf(m, sizeof m, "Cannot open %s.\nRun the installer (Install.bat) to build the game from your ROM.", path); fail(m); }
    size_t n = fread(dst, 1, max, f); fclose(f); return n;
}
static int exists(const char *p) { SDL_PathInfo i; return SDL_GetPathInfo(p, &i); }

static void run_frame(void) {
    for (int line = 0; line < 263; line++) {
        for (int k = 0; k < 16; k++) {                          /* fine interleaving: the CPUs poll each other */
            cpu_run_slice(&arm9_ctx, 50);
            cpu_run_slice(&arm7_ctx, 25);
        }
        machine_tick();
    }
}

/* ---------------------------------------------------------------- layout ---- */
static void layout_size(int *w, int *h) { if (g_set.layout == LAYOUT_SIDE) { *w = 512; *h = 192; } else if (g_set.layout == LAYOUT_WIDE) { *w = 512; *h = 288; } else { *w = 256; *h = 384; } }
static Uint64 last_mouse_ns;                                   /* for the dynamic widescreen: the small screen fades out when the mouse rests */
static int small_screen = -1;                                  /* widescreen: 0 = the top DS screen is the small one, 1 = the bottom (touch) screen, -1 = not widescreen */
static void screen_rects(SDL_FRect *top, SDL_FRect *bot) {
    small_screen = -1;
    if (g_set.layout == LAYOUT_WIDE) {                          /* the big screen in the middle (4:3 in 16:9), the other one small in a corner of the window */
        SDL_FRect big = { 64, 0, 384, 288 }; float sw = 384.0f * g_set.wide_size / 100.0f, sh = sw * 0.75f, m = 4;
        SDL_FRect sm = { (g_set.wide_corner & 1) ? 512 - sw - m : m, (g_set.wide_corner & 2) ? m : 288 - sh - m, sw, sh };
        if (g_set.swap_screens) { *top = sm; *bot = big; small_screen = 0; } else { *top = big; *bot = sm; small_screen = 1; }
        return;
    }
    SDL_FRect a = { 0, 0, 256, 192 }, b = g_set.layout == LAYOUT_SIDE ? (SDL_FRect){ 256, 0, 256, 192 } : (SDL_FRect){ 0, 192, 256, 192 };
    if (g_set.swap_screens) { *top = b; *bot = a; } else { *top = a; *bot = b; }
}
static void apply_layout(int resize) {
    int w, h; layout_size(&w, &h);
    SDL_SetRenderLogicalPresentation(ren, w, h, g_set.integer_scaling ? SDL_LOGICAL_PRESENTATION_INTEGER_SCALE : SDL_LOGICAL_PRESENTATION_LETTERBOX);
    for (int i = 0; i < 2; i++) SDL_SetTextureScaleMode(tex[i], g_set.smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
    if (resize && !g_set.fullscreen) SDL_SetWindowSize(win, w * g_set.window_scale, h * g_set.window_scale);
}

static void sync_menu(void) {
    menu_check(MI_PAUSE, paused); menu_check(MI_TURBO, turbo); menu_check(MI_MUTE, g_set.mute);
    static const int vols[5] = { 100, 75, 50, 25, 0 };
    for (int i = 0; i < 5; i++) menu_check(MI_VOL0 + i, g_set.volume == vols[i]);
    menu_check(MI_CLASSIC, g_set.res3d == 1); menu_check(MI_ENHANCED, g_set.res3d > 1); menu_check(MI_RES1, g_set.res3d == 1); menu_check(MI_RES2, g_set.res3d == 2); menu_check(MI_RES4, g_set.res3d == 4); menu_check(MI_RES8, g_set.res3d == 8); menu_check(MI_HDTEXT, g_set.hd_text); menu_check(MI_SMOOTH, g_set.smooth);
    menu_check(MI_STACKED, g_set.layout == LAYOUT_STACKED); menu_check(MI_SIDE, g_set.layout == LAYOUT_SIDE); menu_check(MI_WIDE, g_set.layout == LAYOUT_WIDE);
    for (int i = 0; i < 4; i++) { menu_check(MI_WCORNER + i, g_set.wide_corner == i); static const int o[4] = { 100, 75, 50, 25 }; menu_check(MI_WOP + i, g_set.wide_opacity == o[i]); }
    for (int i = 0; i < 3; i++) { static const int z[3] = { 25, 33, 50 }; menu_check(MI_WSIZE + i, g_set.wide_size == z[i]); }
    menu_check(MI_WAUTO, g_set.wide_autohide);
    menu_check(MI_SWAP, g_set.swap_screens); menu_check(MI_INTEGER, g_set.integer_scaling); menu_check(MI_FULL, g_set.fullscreen);
    for (int i = 0; i < 6; i++) menu_check(MI_SIZE1 + i, g_set.window_scale == sizes[i]);
    for (int i = 0; i < 5; i++) menu_check(MI_SLOT1 + i, g_set.save_slot == i + 1);
    for (int i = 0; i < 5; i++) { menu_check(MI_LANG1 + i, g_set.language == i + 1); menu_enable(MI_LANG1 + i, is_eu()); }
    menu_check(MI_UPD_AUTO, g_set.update_check); menu_check(MI_SNAP_AUTO, g_set.snap_auto > 0);
    menu_check(MI_FPS, g_set.show_fps); menu_check(MI_PAUSE_BG, g_set.pause_unfocused);
}

static void set_fullscreen(int on) {
    g_set.fullscreen = on;
    if (on) { menu_show(0); SDL_SetWindowFullscreen(win, true); }
    else { SDL_SetWindowFullscreen(win, false); menu_show(1); apply_layout(1); }
}

static void screenshot_to(const char *path) {
    int w, h; layout_size(&w, &h);
    uint32_t *buf = calloc((size_t)w * h, 4); SDL_FRect t, b; screen_rects(&t, &b);
    for (int s = 0; s < 2; s++) { SDL_FRect r = s ? b : t; int rw = (int)r.w, rh = (int)r.h;
        for (int y = 0; y < rh; y++) for (int x = 0; x < rw; x++) { int dx = (int)r.x + x, dy = (int)r.y + y; if (dx >= 0 && dx < w && dy >= 0 && dy < h) buf[dy * w + dx] = fb[s][(y * 192 / rh) * 256 + x * 256 / rw]; } }
    SDL_Surface *s = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_XRGB8888, buf, w * 4);
    if (s) { SDL_SavePNG(s, path); SDL_DestroySurface(s); }
    free(buf);
}

static void screenshot(void) {
    char dir[700], path[800]; snprintf(dir, sizeof dir, "%sscreenshots", base); SDL_CreateDirectory(dir);
    time_t now = time(NULL); struct tm *tm = localtime(&now); char ts[40]; strftime(ts, sizeof ts, "%Y%m%d-%H%M%S", tm);
    snprintf(path, sizeof path, "%s/dbz-%s.png", dir, ts); screenshot_to(path);
}
/* Enhanced: when the PC cannot keep 60 fps at the chosen 3D resolution (many effect polygons, e.g. a Kamehameha, on a handheld) the sound runs dry and
   stutters. So the resolution steps down (never below 2x) while frames take too long, and back up after a quiet stretch (waiting longer after each drop). */
static int ar_last, ar_cap, ar_slow, ar_fast, ar_wait = 600;
static void audio_apply(void) { if (astream) SDL_SetAudioStreamGain(astream, g_set.mute ? 0.0f : g_set.volume / 100.0f); }
/* The sound card takes audio in blocks at its own pace, the game makes one frame of it (16.7 ms) at a time. With nothing
   queued ahead, every block that was asked for just before a frame arrived came up short: a gap, many times a second.
   So a cushion is kept queued (au_target): it is filled with silence when playback starts and once after an underrun,
   and the playback speed follows the queue (within 0.8 percent) so the cushion neither drains nor grows when the PC's
   two clocks (sound card, timer) differ. */
#include <math.h>
static SDL_AtomicInt au_under_n, au_live;                      /* written by the audio thread: the device asked for more than was queued */
static int au_target = 2294, au_under_seen; static float au_ratio = 1.0f;
static void SDLCALL au_get_cb(void *ud, SDL_AudioStream *st, int additional, int total) {
    (void)ud; (void)st; (void)total;
    if (additional > 0 && SDL_GetAtomicInt(&au_live)) SDL_AddAtomicInt(&au_under_n, 1);
}
static void audio_open(void) {
    SDL_AudioSpec spec = { SDL_AUDIO_S16, 2, 32768 }; astream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (!astream) { fprintf(stderr, "audio: %s\n", SDL_GetError()); return; }
    SDL_AudioSpec dev; int fr = 0, chunk = 0, ms = g_set.audio_latency_ms;
    if (SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(astream), &dev, &fr) && dev.freq > 0) chunk = (int)((Sint64)fr * 32768 / dev.freq);
    if (ms <= 0) { ms = chunk * 2000 / 32768 + 40; if (ms < 70) ms = 70; if (ms > 200) ms = 200; }   /* automatic: two device blocks + two frames */
    if (getenv("DBZ_AUDIO_MS")) ms = atoi(getenv("DBZ_AUDIO_MS"));
    au_target = ms * 32768 / 1000;
    SDL_SetAudioStreamGetCallback(astream, au_get_cb, NULL);
    audio_apply(); SDL_ResumeAudioStreamDevice(astream);
}
static void audio_pump(int idle) {
    static int16_t buf[4096 * 2]; static const int16_t zero[1024 * 2]; static int live; static double q_avg;
    int n = audio_drain(buf, 4096);
    if (!astream) return;
    if (idle || turbo) {                                         /* paused / fast forward: drop the samples */
        if (live) { live = 0; SDL_SetAtomicInt(&au_live, 0); SDL_ClearAudioStream(astream); }
        return;
    }
    int under = SDL_GetAtomicInt(&au_under_n), q = SDL_GetAudioStreamQueued(astream) / 4;
    if (!live || under != au_under_seen || q > au_target * 3) { /* start, an underrun, or far too much queued: back to the cushion */
        if (q > au_target * 3) { SDL_ClearAudioStream(astream); q = 0; }
        for (int need = au_target - q; need > 0; need -= 1024) SDL_PutAudioStreamData(astream, zero, (need < 1024 ? need : 1024) * 4);
        au_under_seen = SDL_GetAtomicInt(&au_under_n);
        live = 1; q_avg = au_target; au_ratio = 1.0f; SDL_SetAudioStreamFrequencyRatio(astream, 1.0f); SDL_SetAtomicInt(&au_live, 1);
    }
    SDL_PutAudioStreamData(astream, buf, n * 4);
    q = SDL_GetAudioStreamQueued(astream) / 4;
    q_avg += (q - q_avg) * 0.02;                                 /* about a second of smoothing */
    double r = 1.0 + (q_avg - au_target) / (double)au_target * 0.04; if (r > 1.008) r = 1.008; if (r < 0.992) r = 0.992;
    if (fabs(r - (double)au_ratio) > 0.0002) { au_ratio = (float)r; SDL_SetAudioStreamFrequencyRatio(astream, au_ratio); }
}

static void url_enc(const char *in, char *out, size_t n) {          /* percent-encoding for the prefilled issue */
    static const char hex[] = "0123456789ABCDEF"; size_t o = 0;
    for (; *in && o + 4 < n; in++) { unsigned char c = (unsigned char)*in;
        if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' || c == '_' || c == '.') out[o++] = (char)c;
        else { out[o++] = '%'; out[o++] = hex[c >> 4]; out[o++] = hex[c & 15]; } }
    out[o] = 0;
}
/* ---- bug report (Help > Report a bug, F10): everything needed to see and repeat the problem in one zip: what was on the screens (as drawn at hi-res and as the DS draws
   it), a snapshot of the running game, the save file, the settings, the PC, what was chosen in the menu before. Then the player picks where to send it. The game
   itself sends nothing: a Discord webhook in public source code would be open to everybody. ---- */
static struct { Uint64 ms; int id; } act[40]; static unsigned act_n;      /* the last things chosen (menu or key), oldest overwritten */
static void act_note(int id) { act[act_n % 40].ms = SDL_GetTicks(); act[act_n++ % 40].id = id; }
static const char *act_name(int id) {
    static char s[80]; int o = 0; const char *l = NULL;
    for (const MenuItem *m = g_menu_items; m->kind != MK_STOP; m++) if (m->kind == MK_ITEM && m->id == id) { l = m->label; break; }
    if (!l) { snprintf(s, sizeof s, "item %d", id); return s; }
    for (; *l && o < 78; l++) if (*l != '&') s[o++] = *l;
    s[o] = 0; return s;
}
static char bug_dir[800], bug_info[6000], bug_short[700];
static void dl_open(int kind, int arg, const char *title, const char *text, const char *b0, const char *b1, int def);
static void toast(const char *t, const char *b);
static int sn_busy(void);
static int bug_screens(const char *path) {                                /* both screens, one above the other, with the hi-res pictures where there are any */
    int S = rt_hires_has[0] || rt_hires_has[1] ? rt_hires_scale : 1, W = 256 * S, H = 192 * S; uint32_t *buf = malloc((size_t)W * H * 2 * 4); if (!buf) return 0;
    for (int s = 0; s < 2; s++) for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) buf[(s * H + y) * W + x] = rt_hires_has[s] ? rt_hires_buf[s][y * W + x] : fb[s][(y / S) * 256 + x / S];
    SDL_Surface *sf = SDL_CreateSurfaceFrom(W, H * 2, SDL_PIXELFORMAT_XRGB8888, buf, W * 4); int ok = sf && SDL_SavePNG(sf, path);
    SDL_DestroySurface(sf); free(buf); return ok;
}
static void bug_add(const char *fmt, ...) {
    size_t n = strlen(bug_info); va_list ap; va_start(ap, fmt); vsnprintf(bug_info + n, sizeof bug_info - n, fmt, ap); va_end(ap);
}
static void bug_describe(void) {
    char os[120]; menu_os_version(os, sizeof os); bug_info[0] = 0;
    const char *rn = SDL_GetRendererName(ren), *rf = rompath; for (const char *p = rompath; *p; p++) if (*p == '/' || *p == '\\') rf = p + 1;   /* the file's name only: the folder can hold the player's name */
    snprintf(bug_short, sizeof bug_short, "Version %s, game %.4s, %s\nlayout %d, 3D %dx, HD text %d, language %d, renderer %s\n", APP_VERSION, ram + 0x3FFE00 + 0xC, os, g_set.layout, g_set.res3d, g_set.hd_text, g_set.language, rn ? rn : "?");
    bug_add("%s %s\nGame code: %.4s, ROM file: %s\n", APP_TITLE, APP_VERSION, ram + 0x3FFE00 + 0xC, rf);
    { char vt[300] = "", vp[800]; snprintf(vp, sizeof vp, "%sversion.txt", base); FILE *vf = fopen(vp, "r"); if (vf) { size_t n = fread(vt, 1, sizeof vt - 1, vf); vt[n] = 0; fclose(vf); bug_add("%s\n", vt); } }
    bug_add("\nSystem: %s\nCPU threads: %d, RAM: %d MB\nRenderer: %s, video: %s, audio: %s\n", os, SDL_GetNumLogicalCPUCores(), SDL_GetSystemRAM(), rn ? rn : "?", SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "?", SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "none");
    { int w = 0, h = 0; SDL_GetWindowSizeInPixels(win, &w, &h); const SDL_DisplayMode *dm = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win));
      bug_add("Window: %d x %d, display: %d x %d, %.0f Hz, scale %.2f\n", w, h, dm ? dm->w : 0, dm ? dm->h : 0, dm ? dm->refresh_rate : 0.0f, SDL_GetWindowDisplayScale(win)); }
    bug_add("HD text font: %s\nGamepad: %s\n", rt_text_font_path(), pad && SDL_GetGamepadName(pad) ? SDL_GetGamepadName(pad) : "none");
    bug_add("\nRunning for %u s, 3D frame %u, ARM9 pc %08X, ARM7 pc %08X\nPaused: %d, fast forward: %d, game is saving: %d, last save refused: %d, sound underruns: %d\n", (unsigned)(SDL_GetTicks() / 1000), (unsigned)gx_frames, (unsigned)arm9_ctx.pc, (unsigned)arm7_ctx.pc, paused, turbo, sn_busy(), rt_save_refused != 0, SDL_GetAtomicInt(&au_under_n));
    bug_add("Save slot %d, language %d, layout %d, 3D %dx, HD text %d (all settings: settings.txt)\n", g_set.save_slot, g_set.language, g_set.layout, g_set.res3d, g_set.hd_text);
    bug_add("\nCheats on:"); int any = 0;
    for (int i = 0; i < g_ncheats && strlen(bug_info) < 3600; i++) if (g_cheats[i].on) { bug_add("%s %s", any ? "," : "", g_cheats[i].name); any = 1; }
    bug_add("%s\nMods loaded:", any ? "" : " none"); any = 0;
    for (int i = 0; i < g_nmods && strlen(bug_info) < 4200; i++) if (g_mods[i].loaded) { bug_add("%s %s %s (%d files)", any ? "," : "", g_mods[i].folder, g_mods[i].version, g_mods[i].nfiles); any = 1; }
    bug_add("%s\n\nChosen before (seconds since the start):\n", any ? "" : " none");
    for (unsigned i = act_n > 40 ? act_n - 40 : 0; i < act_n; i++) bug_add("  %6.1f  %s\n", act[i % 40].ms / 1000.0, act_name(act[i % 40].id));
}
static void bug_settings(Zip *z) {                                        /* settings.ini without the ROM's path */
    char p[700], line[1700], *out = calloc(1, 20000); if (!out) return; snprintf(p, sizeof p, "%ssettings.ini", base); settings_save();
    FILE *f = fopen(p, "r"); size_t n = 0;
    if (f) { while (fgets(line, sizeof line, f)) { const char *t = line; while (*t == ' ' || *t == '\t') t++; if (!strncmp(t, "rom", 3)) continue; size_t l = strlen(line); if (n + l < 20000) { memcpy(out + n, line, l); n += l; } } fclose(f); }
    zip_add(z, "settings.txt", out, n); free(out);
}
static void bug_report(void) {
    if (dl_kind) return;                                                  /* a question is open: answer it first */
    char dir[700], f[900], zn[900]; snprintf(dir, sizeof dir, "%sbugreports", base); SDL_CreateDirectory(dir);
    time_t now = time(NULL); char ts[40]; strftime(ts, sizeof ts, "%Y%m%d-%H%M%S", localtime(&now));
    snprintf(bug_dir, sizeof bug_dir, "%s/%s", dir, ts); SDL_CreateDirectory(bug_dir);
    snprintf(zn, sizeof zn, "%s/dbz-bugreport-%s.zip", bug_dir, ts);
    static Zip z; int ok = zip_open(&z, zn);
    if (ok) {
        rt_eeprom_flush_now(); bug_describe();
        snprintf(f, sizeof f, "%s/game.dbzs", bug_dir); const char *se = rt_snap_write(f, APP_VERSION, fb[0], fb[1]);
        if (se) bug_add("\nNo snapshot: %s\n", se); else zip_add_file(&z, "game.dbzs", f);
        SDL_RemovePath(f);
        zip_add(&z, "info.txt", bug_info, strlen(bug_info)); bug_settings(&z);
        snprintf(f, sizeof f, "%s/screenshot-ds.png", bug_dir); screenshot_to(f); zip_add_file(&z, "screenshot-ds.png", f); SDL_RemovePath(f);
        snprintf(f, sizeof f, "%s/screenshot.png", bug_dir); if (bug_screens(f)) zip_add_file(&z, "screenshot.png", f);   /* this one also stays beside the zip, to show in a post */
        zip_add_file(&z, "save.sav", savepath);
        snprintf(f, sizeof f, "%s.refused", savepath); zip_add_file(&z, "save.refused.sav", f);
        ok = zip_close(&z);
    }
    if (!ok) { SDL_RemovePath(zn); dl_open(DL_INFO, 0, "Report a bug", "The report could not be written. Is the disk full or the game folder write-protected?", "OK", NULL, 0); return; }
    dl_open(DL_BUG, 0, "Report a bug", "One file with everything needed to find the problem was made: a picture of both screens, a snapshot of the game as it is now, your save file, your settings and some facts about the PC (not your name, no folders, not the ROM).\n\nNothing was sent. Where do you want to report it? The folder with the file opens too: drag the .zip into your post and write what happened.", "Discord", "GitHub", 0);
    dl_btn[2] = "Only the file"; dl_n = 3;
}
static void bug_send(int where) {                                         /* 0 Discord, 1 GitHub, 2 only the file */
    menu_open_path(bug_dir);
    if (where == 2) return;
    char body[1300]; snprintf(body, sizeof body, "**What happened?**\n\n\n**What did you expect?**\n\n\n**How to repeat it**\n\n\n```\n%s```\n", bug_short);
    if (where == 0) {
        SDL_SetClipboardText(body); menu_open_path(DISCORD_URL);
        toast("Report a bug", "The text of the report is in the clipboard: paste it on Discord (Ctrl+V) and drag the .zip from the opened folder into the same message.");
    } else {
        char eb[1700], url[2000]; url_enc(body, eb, sizeof eb);            /* (Windows opens no address longer than about 2000 characters; the rest is in the zip) */
        snprintf(url, sizeof url, REPO_URL "/issues/new?title=Bug%%3A%%20&labels=bug&body=%s", eb); menu_open_path(url);
        toast("Report a bug", "Describe what happened in the form that opened and drag the .zip from the opened folder into it.");
    }
}

/* ---- update check: a thread asks the GitHub releases API at start; a newer release shows a clickable strip in the game window ---- */
static int ver_part(const char **s) { while (**s && (**s < '0' || **s > '9')) (*s)++; int v = atoi(*s); while (**s >= '0' && **s <= '9') (*s)++; return v; }
static int ver_newer(const char *a, const char *b) { for (int k = 0; k < 3; k++) { int x = ver_part(&a), y = ver_part(&b); if (x != y) return x > y; } return 0; }
static char upd_tag[40]; static SDL_AtomicInt upd_state;             /* 0 working, 1 newer release (upd_tag), 2 current, 3 no answer */
static int upd_fetch(void) {
    static char body[16384]; char path[200]; snprintf(path, sizeof path, "/repos/%s/releases/latest", REPO_SLUG);
    const char *fake = getenv("DBZ_FAKE_RELEASE");                     /* tests of the update strip without the network: the newest release's tag */
    if (fake) { snprintf(upd_tag, sizeof upd_tag, "%s", fake); return ver_newer(upd_tag, APP_VERSION) ? 1 : 2; }
    if (!menu_http_get("api.github.com", path, body, sizeof body)) return 3;
    char *t = strstr(body, "\"tag_name\""); if (!t || !(t = strchr(t + 10, '"'))) return 3;
    t++; int i = 0; for (; i < 39 && t[i] && t[i] != '"'; i++) upd_tag[i] = t[i]; upd_tag[i] = 0;
    const char *cur = getenv("DBZ_FAKE_VERSION"); return ver_newer(upd_tag, cur ? cur : APP_VERSION) ? 1 : 2;       /* DBZ_FAKE_VERSION: tests of the update window */
}
static int SDLCALL upd_thread(void *arg) { (void)arg; SDL_SetAtomicInt(&upd_state, upd_fetch()); return 0; }
static void upd_start(void) { SDL_SetAtomicInt(&upd_state, 0); SDL_Thread *t = SDL_CreateThread(upd_thread, "update", NULL); if (t) SDL_DetachThread(t); else SDL_SetAtomicInt(&upd_state, 3); }
/* ---- live update: the updater (installer/update.ps1, Update.sh) downloads and builds the new version in update/stage while the game keeps running and
   reports through update/status.txt (state, percent, text); when it is ready the game offers a restart, which only swaps the files and starts again ---- */
static int upd_job;                                                    /* 0 none, 1 working in the background, 2 ready to install */
static int upd_pct; static char upd_msg[200], upd_root[700];
static int upd_spawn(const char *mode, int wait_for_exit) {
    char script[900], tag[48], gdir[700]; snprintf(tag, sizeof tag, "%s", upd_tag); snprintf(gdir, sizeof gdir, "%s", base); { size_t n = strlen(gdir); while (n > 1 && (gdir[n - 1] == '/' || gdir[n - 1] == '\\')) gdir[--n] = 0; } snprintf(upd_root, sizeof upd_root, "%s..", base);
#ifdef _WIN32
    snprintf(script, sizeof script, "%s/installer/update.ps1", upd_root);
    if (!exists(script)) return 0;
    const char *args[] = { "powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", script, "-Mode", mode, "-Tag", tag, "-Dest", upd_root, "-GameDir", gdir, wait_for_exit ? "-WaitProcess" : "-Quiet", wait_for_exit ? "dbz" : "1", NULL };
#else
    snprintf(script, sizeof script, "%s/Update.sh", upd_root);
    if (!exists(script)) return 0;
    const char *args[] = { "sh", script, mode, tag, upd_root, gdir, NULL }; (void)wait_for_exit;
#endif
    SDL_PropertiesID pr = SDL_CreateProperties();
    SDL_SetPointerProperty(pr, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)args);
    SDL_SetBooleanProperty(pr, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);          /* no console window, no stdin */
    SDL_Process *p = SDL_CreateProcessWithProperties(pr); SDL_DestroyProperties(pr);
    if (!p) return 0; SDL_DestroyProcess(p); return 1;
}
/* the mod editor is a program of its own next to the game (tools/dbzpack, docs/MODS.md); it opens its page in the browser and ends by itself */
static void mod_editor(void) {
    char exe[800], dir[700]; snprintf(dir, sizeof dir, "%s", base); { size_t n = strlen(dir); while (n > 1 && (dir[n - 1] == '/' || dir[n - 1] == '\\')) dir[--n] = 0; }
#ifdef _WIN32
    snprintf(exe, sizeof exe, "%sdbzpack.exe", base);
#else
    snprintf(exe, sizeof exe, "%sdbzpack", base);
#endif
    if (!exists(exe)) { menu_message(win, "Mod editor", "The editor (dbzpack) is not in the game folder. Run the installer again to get it."); return; }
    const char *args[] = { exe, "edit", dir, NULL };
    SDL_PropertiesID pr = SDL_CreateProperties();
    SDL_SetPointerProperty(pr, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)args);
    SDL_SetBooleanProperty(pr, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
    SDL_Process *p = SDL_CreateProcessWithProperties(pr); SDL_DestroyProperties(pr);
    if (!p) { menu_message(win, "Mod editor", "The editor could not be started."); return; }
    SDL_DestroyProcess(p); toast("Mod editor", "It opens in your browser.");
}
static void upd_run(void) {
    char sp[800]; snprintf(sp, sizeof sp, "%s../update", base); SDL_CreateDirectory(sp); snprintf(sp, sizeof sp, "%s../update/status.txt", base); SDL_RemovePath(sp);
    if (!upd_spawn("stage", 0)) { menu_message(win, "Update", "The updater could not be started. The download page is opened instead."); menu_open_path(REPO_URL "/releases/latest"); return; }
    upd_job = 1; upd_pct = 0; snprintf(upd_msg, sizeof upd_msg, "Starting...");
}
static void upd_finish_run(void) {                                      /* the one confirmation was given at the start: swap the files and start the new version */
    rt_eeprom_flush_now(); settings_save();
    if (upd_spawn("finish", 1)) running = 0; else { upd_job = 2; menu_message(win, "Update", "The new version is ready, but the updater could not be started to finish it. Try Help > Check for updates again."); }
}
static void upd_poll(void) {                                           /* once a second while a job runs: reads update/status.txt */
    char sp[800], buf[400] = { 0 }; snprintf(sp, sizeof sp, "%s../update/status.txt", base);
    FILE *f = fopen(sp, "r"); if (!f) return; size_t n = fread(buf, 1, sizeof buf - 1, f); fclose(f); buf[n] = 0;
    char st[16] = { 0 }; int pct = 0; char *nl = strchr(buf, '\n'), *nl2 = nl ? strchr(nl + 1, '\n') : NULL; if (!nl2) return;
    *nl = 0; *nl2 = 0; snprintf(st, sizeof st, "%s", buf); pct = atoi(nl + 1); char *txt = nl2 + 1; txt[strcspn(txt, "\r\n")] = 0;
    upd_pct = pct; snprintf(upd_msg, sizeof upd_msg, "%s", txt);
    if (!strcmp(st, "ready")) { upd_job = 2; upd_finish_run(); }
    else if (!strcmp(st, "error")) { upd_job = 0; char m[400]; snprintf(m, sizeof m, "The update failed:\n%s\n\nNothing was changed. Details: update/update.log", txt); menu_message(win, "Update", m); }
}
static void upd_ask(int manual) {
    char m[400];
    if (upd_job == 1) { if (manual) menu_message(win, "Update", "The update is being prepared in the background. The game asks for a restart when it is ready."); return; }
    if (upd_job == 2) { upd_finish_run(); return; }
    if (SDL_GetAtomicInt(&upd_state) == 1) {
        snprintf(m, sizeof m, "Version %s is available (you have " APP_VERSION ").\n\nUpdate now? The new version is downloaded and built in the background while you keep playing (a few minutes). When it is ready the game restarts by itself, so save at a save point first. Your saves and settings stay.", upd_tag);
        if (menu_confirm(win, "Update available", m)) upd_run();
    } else if (manual) {
        if (SDL_GetAtomicInt(&upd_state) == 2) menu_message(win, "Check for updates", "You have the newest version (" APP_VERSION ").");
        else menu_message(win, "Check for updates", "No published release was found (or there is no internet connection).\nYou have version " APP_VERSION ".");
    }
}
/* the update in the game window (no pop-up), a strip at the bottom in the panels' style: "available" (click it or F6 starts the background update,
   the x hides it for this session), then the progress with a bar */
static int upd_hidden; static float upd_wx = -1, upd_wy = -1;               /* the mouse in window coordinates */
static int upd_banner_on(void) { return upd_job == 0 && !upd_hidden && SDL_GetAtomicInt(&upd_state) == 1; }
static int upd_banner_click(float wx, float wy) {                      /* 1 = the click belonged to the strip */
    if (!upd_banner_on()) return 0; int at = ui_banner_at(wx, wy);
    if (at == 2) upd_hidden = 1; else if (at == 1) upd_run();
    return at != 0;
}
static void upd_draw(void) {
    char t[160], m[300];
    if (upd_job == 1) {
        int p = upd_pct < 0 ? 0 : upd_pct > 100 ? 100 : upd_pct;
        snprintf(t, sizeof t, "Updating to %s  %d%%", upd_tag, p); ui_banner(t, upd_msg, p, 0, 0);
    } else if (upd_banner_on()) {
        snprintf(t, sizeof t, "Update %s available", upd_tag);
        snprintf(m, sizeof m, "Click here or press F6 to install it.\nThe game restarts when it is ready: save first.");
        ui_banner(t, m, -1, 1, ui_banner_at(upd_wx, upd_wy));
    }
}
static void check_update(void) {                                       /* from the menu: asks right now */
    SDL_SetAtomicInt(&upd_state, upd_fetch()); upd_ask(1);
}
static void handle(int id);
static void ch_refilter(void) {
    ch_nvis = 0;
    for (int i = 0; i < g_ncheats; i++) {
        Cheat *c = &g_cheats[i];
        if (c->parent >= 0 && !g_cheats[c->parent].open) continue;
        if (ch_nvis >= CHEATS_MAX) break;
        ch_vis[ch_nvis++] = i;
    }
    if (ch_sel >= ch_nvis) ch_sel = ch_nvis ? ch_nvis - 1 : 0;
}
static void ch_load(void) {
    char hdr[16] = { 0 }; memcpy(hdr, ram + 0x3FFE00 + 0xC, 4);
    snprintf(ch_ini, sizeof ch_ini, "%scheats.ini", base);
    uint32_t crc = 0xFFFFFFFF; for (int i = 0; i < 0x15E; i++) { crc ^= ram[0x3FFE00 + i]; for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & -(crc & 1)); } crc = ~crc;
    ch_codes = cheats_load(hdr, crc, ch_ini); ch_refilter();
}
/* ------------------------------------------------------------ save backups ---- */
/* <game>/backups/<save name>_<date>-<time>_<why>.sav: made when the game starts, before the first cheat that changes game data is turned on,
   before a backup is restored and before a save is imported. The newest 20 per save file are kept. */
static void bk_dir(char *out, size_t n) { snprintf(out, n, "%sbackups", base); }
static const char *save_stem(void) { static char st[200]; const char *f = strrchr(savepath, '/'), *g = strrchr(savepath, '\\'); if (g > f) f = g; snprintf(st, sizeof st, "%s", f ? f + 1 : savepath); char *d = strrchr(st, '.'); if (d) *d = 0; return st; }
static int read_all(const char *path, uint8_t *buf, size_t n) { FILE *f = fopen(path, "rb"); if (!f) return 0; size_t k = fread(buf, 1, n, f); fclose(f); return (int)k; }
static int cmp_desc(const void *a, const void *b) { return strcmp(*(const char *const *)b, *(const char *const *)a); }
static void bk_scan(void) {                                              /* newest first */
    char dir[700], pat[260]; bk_dir(dir, sizeof dir); snprintf(pat, sizeof pat, "%s_*.sav", save_stem());
    int n = 0; char **f = SDL_GlobDirectory(dir, pat, SDL_GLOB_CASEINSENSITIVE, &n);
    bk_n = 0; if (f) { qsort(f, (size_t)n, sizeof *f, cmp_desc); for (int i = 0; i < n && bk_n < 40; i++) snprintf(bk_name[bk_n++], sizeof bk_name[0], "%s", f[i]); }
    if (f && n > 20) for (int i = 20; i < n; i++) { char p[1000]; snprintf(p, sizeof p, "%s/%s", dir, f[i]); remove(p); }   /* prune */
    if (n > 20) bk_n = bk_n > 20 ? 20 : bk_n;
    SDL_free(f);
    static uint8_t buf[0x10000];
    for (int i = 0; i < bk_n; i++) { char p[1000]; snprintf(p, sizeof p, "%s/%s", dir, bk_name[i]); bk_valid[i] = read_all(p, buf, sizeof buf) == 0x10000 ? rt_save_valid_files(buf) : 0; }
    if (bk_sel >= bk_n) bk_sel = bk_n ? bk_n - 1 : 0;
}
static int bk_make(const char *why) {                                    /* copies the save file as it is on disk; 1 = done (or nothing to back up) */
    static uint8_t cur[0x10000], last[0x10000];
    int n = read_all(savepath, cur, sizeof cur); if (n != 0x10000 || !rt_save_valid_files(cur)) return 1;   /* no save yet, or nothing valid in it */
    char dir[700]; bk_dir(dir, sizeof dir); SDL_CreateDirectory(dir);
    bk_scan();
    if (bk_n) { char p[1000]; snprintf(p, sizeof p, "%s/%s", dir, bk_name[0]); if (read_all(p, last, sizeof last) == 0x10000 && !memcmp(cur, last, sizeof cur)) return 1; }   /* the same as the newest backup */
    char stamp[40], p[1000]; time_t now = time(NULL); strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", localtime(&now));
    snprintf(p, sizeof p, "%s/%s_%s_%s.sav", dir, save_stem(), stamp, why);
    FILE *o = fopen(p, "wb"); if (!o) return 0; int ok = fwrite(cur, 1, sizeof cur, o) == sizeof cur; ok &= fclose(o) == 0;
    bk_scan(); return ok;
}
static void dl_open(int kind, int arg, const char *title, const char *text, const char *b0, const char *b1, int def) {
    dl_kind = kind; dl_arg = arg; dl_sel = def; dl_btn[0] = b0; dl_btn[1] = b1; dl_n = b1 ? 2 : 1;
    snprintf(dl_title, sizeof dl_title, "%s", title); snprintf(dl_text, sizeof dl_text, "%s", text);
}
static void ch_set(int i);
static void share_send(int where);
static void sn_take(int e, int quiet); static void sn_load(int e, int force); static void sn_delete(int e);
static void dl_answer(int b) {                                           /* b = button, -1 = cancelled */
    int kind = dl_kind; dl_kind = DL_NONE;
    if (kind == DL_RISKY && b == 0) ch_set(dl_arg);
    else if (kind == DL_MODS && b == 0) { rt_eeprom_flush_now(); settings_save(); menu_relaunch(); running = 0; }
    else if (kind == DL_SNAPMODS && b == 0) sn_load(dl_arg, 1);
    else if (kind == DL_SNAPSAVE && b == 0) sn_take(dl_arg, 0);
    else if (kind == DL_SNAPDEL && b == 0) sn_delete(dl_arg);
    else if (kind == DL_BUG && b >= 0) bug_send(b);
    else if (kind == DL_SHARE && b >= 0) share_send(b);
    else if (kind == DL_REFUSED && b == 0) { for (int i = 0; i < g_ncheats; i++) g_cheats[i].on = 0; cheats_save(); }
    else if (kind == DL_RESTORE && b == 0) {
        char dir[700], p[1000]; bk_dir(dir, sizeof dir); snprintf(p, sizeof p, "%s/%s", dir, bk_name[dl_arg]);
        rt_eeprom_flush_now(); bk_make("before-restore");
        const char *e = rt_eeprom_import(p);
        if (e) dl_open(DL_INFO, 0, "Restore a backup", e, "OK", NULL, 0); else { settings_save(); menu_relaunch(); running = 0; }
    }
}
static void dl_key(SDL_Scancode sc) {
    switch (sc) {
    case SDL_SCANCODE_LEFT: case SDL_SCANCODE_UP: if (dl_sel > 0) dl_sel--; break;
    case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_DOWN: case SDL_SCANCODE_TAB: if (dl_sel + 1 < dl_n) dl_sel++; break;
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_SPACE: case SDL_SCANCODE_KP_ENTER: dl_answer(dl_sel); break;
    case SDL_SCANCODE_ESCAPE: dl_answer(-1); break;
    default: break;
    }
}
static const char *dl_btn_text(int i) { return dl_btn[i]; }

/* ------------------------------------------------------------ cheat list ---- */
static int cheats_backed_up;                                             /* this session's save was backed up before a cheat changed game data */
static void ch_set(int i) {                                              /* toggles code i (after any question) */
    Cheat *c = &g_cheats[i];
    if (!c->folder && !c->on && c->hook != 2 && !cheats_backed_up) { rt_eeprom_flush_now(); bk_make("before-cheats"); cheats_backed_up = 1; }
    cheats_toggle(i); ch_refilter();
}
static void ch_choose(int i) {
    Cheat *c = &g_cheats[i];
    if (c->folder) { cheats_toggle(i); ch_refilter(); return; }
    if (c->unsupported) return;
    if (!c->on && c->risky) {
        char m[1200]; snprintf(m, sizeof m, "\"%s\" warns about itself:\n%s\n\nYour save is backed up first (Game > Save backups... brings it back), and a save that would come out broken is never written over a good one. Turn it on?", c->name, c->note && *c->note ? c->note : "(no note)");
        dl_open(DL_RISKY, i, "Risky cheat", m, "Turn it on", "Cancel", 1); return;
    }
    ch_set(i);
}
static void ch_key(SDL_Scancode sc) {
    switch (sc) {
    case SDL_SCANCODE_UP: if (ch_sel > 0) ch_sel--; break;
    case SDL_SCANCODE_DOWN: if (ch_sel + 1 < ch_nvis) ch_sel++; break;
    case SDL_SCANCODE_PAGEUP: ch_sel = ch_sel > 10 ? ch_sel - 10 : 0; break;
    case SDL_SCANCODE_PAGEDOWN: ch_sel = ch_sel + 10 < ch_nvis ? ch_sel + 10 : (ch_nvis ? ch_nvis - 1 : 0); break;
    case SDL_SCANCODE_LEFT: if (ch_nvis) { Cheat *c = &g_cheats[ch_vis[ch_sel]]; if (c->folder && c->open) ch_choose(ch_vis[ch_sel]); else if (c->parent >= 0) { for (int k = 0; k < ch_nvis; k++) if (ch_vis[k] == c->parent) ch_sel = k; } } break;
    case SDL_SCANCODE_RIGHT: if (ch_nvis) { Cheat *c = &g_cheats[ch_vis[ch_sel]]; if (c->folder && !c->open) ch_choose(ch_vis[ch_sel]); } break;
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_SPACE: case SDL_SCANCODE_KP_ENTER: if (ch_nvis) ch_choose(ch_vis[ch_sel]); break;
    case SDL_SCANCODE_ESCAPE: handle(MI_CHEATS); break;
    case SDL_SCANCODE_F4: handle(MI_CHEATS); break;
    default: break;
    }
}
static void ch_draw(void) {
    static UiRow rows[CHEATS_MAX + 1];
    char info[64]; snprintf(info, sizeof info, "%d on", cheats_active());
    if (!ch_codes || !ch_nvis) { UiRow r = { "No codes for this game.", NULL, 0, -1, 0, 1, 0, 0 }; ui_list("Cheats", info, &r, 1, 0, &ch_top, NULL, "F4 / Esc: close"); return; }
    for (int k = 0; k < ch_nvis; k++) {
        Cheat *c = &g_cheats[ch_vis[k]];
        rows[k] = (UiRow){ c->name, c->unsupported ? "not available" : c->risky ? "risky" : NULL, c->depth, c->folder ? -1 : c->on, c->folder ? (c->open ? 2 : 1) : 0, c->unsupported, c->risky && !c->unsupported, 0 };
    }
    Cheat *c = &g_cheats[ch_vis[ch_sel]];
    const char *note = c->unsupported ? "This code changes the game's program code or the DS hardware, which cannot work in this version (the game is recompiled, not emulated)." : c->note;
    ui_list("Cheats", info, rows, ch_nvis, ch_sel, &ch_top, note,
            "Enter / A: on / off    Left / Right: fold    Esc / B: close");
}
static void bk_key(SDL_Scancode sc) {
    switch (sc) {
    case SDL_SCANCODE_UP: if (bk_sel > 0) bk_sel--; break;
    case SDL_SCANCODE_DOWN: if (bk_sel + 1 < bk_n) bk_sel++; break;
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_SPACE: case SDL_SCANCODE_KP_ENTER:
        if (bk_n) { char m[600]; snprintf(m, sizeof m, "Put this backup back as your save?\n%s\n\nYour current save is backed up first. The game restarts: anything not saved at a save point is lost.", bk_name[bk_sel]);
            dl_open(DL_RESTORE, bk_sel, "Restore a backup", m, "Restore", "Cancel", 1); } break;
    case SDL_SCANCODE_O: { char d[700]; bk_dir(d, sizeof d); SDL_CreateDirectory(d); menu_open_path(d); break; }
    case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_F8: bk_open = 0; break;
    default: break;
    }
}
static void bk_draw(void) {
    static UiRow rows[40]; static char lab[40][120], rt[40][40];
    for (int i = 0; i < bk_n; i++) {                                     /* <stem>_YYYYmmdd-HHMMSS_<why>.sav -> "2026-12-11 14:03:22  (before cheats)" */
        const char *t = bk_name[i] + strlen(save_stem()) + 1; char why[60] = "";
        const char *u = strchr(t, '_'); if (u) { snprintf(why, sizeof why, "%s", u + 1); char *d = strrchr(why, '.'); if (d) *d = 0; for (char *q = why; *q; q++) if (*q == '-') *q = ' '; }
        if (strlen(t) >= 15) snprintf(lab[i], sizeof lab[0], "%.4s-%.2s-%.2s  %.2s:%.2s:%.2s   %s", t, t + 4, t + 6, t + 9, t + 11, t + 13, why); else snprintf(lab[i], sizeof lab[0], "%s", t);
        int v = bk_valid[i];
        snprintf(rt[i], sizeof rt[0], v == 2 ? "2 saved games" : v == 1 ? "1 saved game" : "broken");
        rows[i] = (UiRow){ lab[i], rt[i], 0, -1, 0, v == 0, 0, 0 };
    }
    if (!bk_n) { static UiRow r = { "No backups yet (one is made each time the game starts).", NULL, 0, -1, 0, 1, 0, 0 }; ui_list("Save backups", save_stem(), &r, 1, 0, &bk_top, NULL, "O: open the folder    Esc / B: close"); return; }
    ui_list("Save backups", save_stem(), rows, bk_n, bk_sel, &bk_top,
            "Made when the game starts, before the first cheat, before a restore and before an import. The newest 20 are kept in the backups folder.",
            "Enter / A: restore    O: open the folder    Esc / B: close");
}
/* ---- Mods: the list of folders in <game>/mods; turning one on or off takes effect at the next start (the game reads its files once) ---- */
static void md_toggle(int i) {
    ModInfo *m = &g_mods[i]; m->enabled = !m->enabled; md_changed = 1;
    if (m->enabled && m->with[0]) for (int k = 0; k < g_nmods; k++) if (!_stricmp(g_mods[k].folder, m->with)) g_mods[k].enabled = 1;
    char out[sizeof g_set.mods_off] = ""; size_t n = 0;
    for (int k = 0; k < g_nmods; k++) if (!g_mods[k].enabled && n + strlen(g_mods[k].folder) + 2 < sizeof out) n += (size_t)snprintf(out + n, sizeof out - n, "%s%s", n ? ";" : "", g_mods[k].folder);
    snprintf(g_set.mods_off, sizeof g_set.mods_off, "%s", out); settings_save();
}
static void md_builtin_refresh(const char *folder, const char *dir) {
    for (size_t o = 0; o < sizeof builtin_old / sizeof *builtin_old; o++) for (size_t j = 0; j < sizeof builtin_mods / sizeof *builtin_mods; j++) {
        if (strcmp(builtin_old[o].folder, folder) || strcmp(builtin_mods[j].folder, folder) || strcmp(builtin_mods[j].path, builtin_old[o].path)) continue;
        char f[1000]; snprintf(f, sizeof f, "%s/%s", dir, builtin_mods[j].path); size_t n = 0; uint8_t *t = SDL_LoadFile(f, &n); uint32_t h = 0x811C9DC5u;
        for (size_t i = 0; t && i < n; i++) h = (h ^ t[i]) * 0x01000193u;
        if (t && h == builtin_old[o].hash) SDL_SaveFile(f, builtin_mods[j].text, strlen(builtin_mods[j].text));
        SDL_free(t);
    }
}
/* The mods that come with the game are put into the mods folder once, turned off; one the player deletes stays away. */
static void md_builtin(void) {
    const int n = (int)(sizeof builtin_mods / sizeof *builtin_mods);
    for (int i = 0, k; i < n; i = k) {
        const char *folder = builtin_mods[i].folder; for (k = i; k < n && !strcmp(builtin_mods[k].folder, folder); k++) {}
        char had[440], me[80], d[900]; snprintf(had, sizeof had, ";%s;", g_set.mods_given); snprintf(me, sizeof me, ";%s;", folder); snprintf(d, sizeof d, "%s/%s", md_dir, folder);
        if (strstr(had, me)) { md_builtin_refresh(folder, d); continue; }
        size_t g = strlen(g_set.mods_given), o = strlen(g_set.mods_off); if (g + strlen(folder) + 2 > sizeof g_set.mods_given || o + strlen(folder) + 2 > sizeof g_set.mods_off) continue;
        int off = 0;
        if (SDL_GetPathInfo(d, NULL)) {                                  /* there already: ours when the settings were lost (then off again), else the player's own */
            char f[1000]; snprintf(f, sizeof f, "%s/mod.ini", d); size_t n1 = 0; char *t = SDL_LoadFile(f, &n1); off = t && n1 == strlen(builtin_mods[i].text) && !memcmp(t, builtin_mods[i].text, n1); SDL_free(t);
        } else {
            int ok = 1;
            for (int j = i; j < k; j++) {
                char f[1000]; snprintf(f, sizeof f, "%s/%s", d, builtin_mods[j].path); char *q = strrchr(f, '/'); *q = 0; ok &= SDL_CreateDirectory(f); *q = '/'; ok &= SDL_SaveFile(f, builtin_mods[j].text, strlen(builtin_mods[j].text));
            }
            off = 1; if (!ok) { fprintf(stderr, "mods: %s cannot be written\n", d); continue; }
        }
        char list[sizeof g_set.mods_off + 2]; snprintf(list, sizeof list, ";%s;", g_set.mods_off);
        if (off && !strstr(list, me)) snprintf(g_set.mods_off + o, sizeof g_set.mods_off - o, "%s%s", o ? ";" : "", folder);
        snprintf(g_set.mods_given + g, sizeof g_set.mods_given - g, "%s%s", g ? ";" : "", folder); settings_save();
    }
}
static void md_close(void) {
    md_open = 0;
    int differ = 0; for (int i = 0; i < g_nmods; i++) if ((g_mods[i].enabled && g_mods[i].ok) != g_mods[i].loaded && (g_mods[i].nfiles + g_mods[i].nnew + g_mods[i].nedits || g_mods[i].loaded)) differ = 1;
    if (md_changed && differ) dl_open(DL_MODS, 0, "Mods", "The game loads its files once, at the start. Restart now to use the mods as you set them?\n\nAnything not saved at a save point in the game is lost.", "Restart now", "Later", 0);
    md_changed = 0;
}
/* S: one zip of the chosen mod in <game>/shared, for the author's Discord or a GitHub issue. Nothing is sent by the game. Only what a mod is made of
   goes in, and of a changed file of the game only the changes (rt_mods_share): the zip is meant for everybody to see. */
static char share_name[96], share_text[700];
static int share_skip(const char *dir, const char *rel) {                 /* a hidden file (.git), Windows' own, or something behind a link */
    char f[1400]; size_t d = strlen(dir) + 1; snprintf(f, sizeof f, "%s/%s", dir, rel);
    for (char *q = f + d, *s = q; ; q++) if (*q == '/' || *q == '\\' || !*q) {
        char c = *q; *q = 0; if (*s == '.' || !SDL_strcasecmp(s, "thumbs.db") || !SDL_strcasecmp(s, "desktop.ini") || path_is_link(f)) return 1;
        *q = c; if (!c) return 0; s = q + 1;
    }
}
static int share_text_file(const char *rel) {                             /* what the game or the editor reads of a mod besides data/, and a few words about it */
    static const char *const in[] = { "tables/", "texts/", "scripts/", "sprites/", "forms/", "editor/" }, *const about[] = { "readme", "credits", "license", "changelog" };
    const char *e = strrchr(rel, '.'); if (!e || (SDL_strcasecmp(e, ".txt") && SDL_strcasecmp(e, ".tsv") && SDL_strcasecmp(e, ".md"))) return 0;
    for (size_t i = 0; i < sizeof in / sizeof *in; i++) if (!SDL_strncasecmp(rel, in[i], strlen(in[i]))) return SDL_strcasecmp(e, ".md") != 0;
    for (size_t i = 0; i < sizeof about / sizeof *about; i++) if (!SDL_strncasecmp(rel, about[i], strlen(about[i])) && !strchr(rel, '/')) return 1;
    return 0;
}
#define SHARE_NEEDS "0.9.1"                                                /* the first version that reads data/<path>.diff */
static const char *share_pack(const ModInfo *m, const char *dir, const char *zn, int *whole, int *left) {      /* NULL = packed, else why not */
    static Zip z; int n = 0, files = 0, diffs = 0; const char *why = NULL;
    if (path_is_link(dir)) return "Its folder is a link to another place.";
    char **l = SDL_GlobDirectory(dir, NULL, 0, &n); if (!l) return "Its folder cannot be read.";
    if (!zip_open(&z, zn)) { SDL_free(l); return "The game folder is write-protected."; }
    for (int i = 0; i < n && !why; i++) {
        char f[1400], nm[600]; SDL_PathInfo pi; snprintf(f, sizeof f, "%s/%s", dir, l[i]); for (char *q = l[i]; *q; q++) if (*q == '\\') *q = '/';
        if (!SDL_GetPathInfo(f, &pi) || pi.type != SDL_PATHTYPE_FILE) continue;
        int data = !SDL_strncasecmp(l[i], "data/", 5); size_t len = strlen(f); if (!SDL_strcasecmp(l[i], "mod.ini")) continue;      /* (the last one) */
        if (share_skip(dir, l[i]) || (!data && !share_text_file(l[i]))) { (*left)++; continue; }
        if (data && len > 5 && !SDL_strcasecmp(f + len - 5, ".diff")) { f[len - 5] = 0; if (SDL_GetPathInfo(f, &pi)) continue; f[len - 5] = '.'; }      /* the whole file beside it is the newer one */
        size_t sz = 0, dn = 0, own = 0; uint8_t *d = SDL_LoadFile(f, &sz), *diff = NULL; if (!d) { why = "One of its files cannot be read."; break; }
        int kind = data ? rt_mods_share(l[i] + 5, d, sz, &diff, &dn, &own) : SHARE_WHOLE;
        if (!data && (diff = (uint8_t *)rt_mods_share_text(l[i], (const char *)d, sz))) dn = strlen((const char *)diff);
        snprintf(nm, sizeof nm, "%s/%s%s", m->folder, l[i], kind == SHARE_DIFF ? ".diff" : "");
        if (kind == SHARE_NO) (*left)++;
        else if (kind != SHARE_SAME) {
            if (strlen(nm) >= sizeof z.e[0].name) why = "The path of one of its files is too long.";
            else if (z.n >= ZIP_MAX - 1) why = "It has more than 400 files.";
            else { zip_add(&z, nm, diff ? diff : d, diff ? dn : sz); files++; *whole += data && own > sz / 2; diffs += kind == SHARE_DIFF || (data && nm[strlen(nm) - 1] == 'f' && strlen(nm) > 5 && !strcmp(nm + strlen(nm) - 5, ".diff")); }
        }
        free(diff); SDL_free(d);
    }
    SDL_free(l);
    if (!why) {                                                             /* mod.ini; an older version of the game does not know .diff and would say nothing */
        char f[1400], nm[200]; size_t sz = 0; snprintf(f, sizeof f, "%s/mod.ini", dir); snprintf(nm, sizeof nm, "%s/mod.ini", m->folder); char *t = SDL_LoadFile(f, &sz), *o = t ? malloc(sz + 64) : NULL;
        if (!o) why = "Its mod.ini cannot be read."; else { memcpy(o, t, sz); if (diffs && (!m->needs[0] || ver_newer(SHARE_NEEDS, m->needs))) sz += (size_t)snprintf(o + sz, 64, "\nneeds = %s\n", SHARE_NEEDS); zip_add(&z, nm, o, sz); }
        free(o); SDL_free(t);
    }
    int ok = zip_close(&z); return why ? why : !files ? "There is nothing in it yet." : !ok ? "The file could not be written (is the disk full?)." : NULL;
}
static void md_share(const ModInfo *m) {
    if (dl_kind) return;
    for (size_t i = 0; i < sizeof builtin_mods / sizeof *builtin_mods; i++) if (!strcmp(builtin_mods[i].folder, m->folder)) { dl_open(DL_INFO, 0, "Share a mod", "This mod comes with the game. Choose one of your own: made with the mod editor (E) or by hand.", "OK", NULL, 0); return; }
    char dir[1000], out[1000], zn[1100], tmp[1110], t[1300]; snprintf(dir, sizeof dir, "%s/%s", md_dir, m->folder); snprintf(out, sizeof out, "%sshared", base); SDL_CreateDirectory(out); snprintf(zn, sizeof zn, "%s/%s.zip", out, m->folder); snprintf(tmp, sizeof tmp, "%s.new", zn);
    int whole = 0, left = 0; const char *why = share_pack(m, dir, tmp, &whole, &left);
    if (!why && !SDL_RenamePath(tmp, zn)) why = "The older .zip of it cannot be replaced (is it open somewhere?).";
    if (why) { SDL_RemovePath(tmp); snprintf(t, sizeof t, "The mod could not be packed. %s", why); dl_open(DL_INFO, 0, "Share a mod", t, "OK", NULL, 0); return; }
    snprintf(share_name, sizeof share_name, "%s", m->name);
    snprintf(share_text, sizeof share_text, "**Mod: %s** %s\nBy: %s\n%s\n\nIt may be added to the game: yes / no\nI made everything in it myself: yes / no\n", m->name, m->version, m->author, m->desc);
    int o = snprintf(t, sizeof t, "%s is packed into one file: shared/%s.zip in the game folder. Of changed game files only your changes are in it.\n\nNothing was sent. Where do you want to post it? If you like, it can become part of the game.", m->name, m->folder);
    if (whole) o += snprintf(t + o, sizeof t - o, "\n\nFiles that are mostly new: %d. Share them only if the drawings in them are your own.", whole);
    if (left) snprintf(t + o, sizeof t - o, "\n\nLeft out: %d (links, hidden files, and what is no part of a mod).", left);
    dl_open(DL_SHARE, 0, "Share a mod", t, "Discord", "GitHub", 0); dl_btn[2] = "Only the file"; dl_n = 3;
}
static void share_send(int where) {                                       /* 0 Discord, 1 GitHub, 2 only the file */
    char p[800]; snprintf(p, sizeof p, "%sshared", base); menu_open_path(p); if (where == 2) return;
    SDL_SetClipboardText(share_text);
    if (where == 0) { menu_open_path(DISCORD_URL); dl_open(DL_INFO, 0, "Share a mod", "Discord and the folder with the .zip are open now.\n\n1. Go to the support channel.\n2. Paste the text that is ready for you (Ctrl+V).\n3. Drag the .zip into the same message.", "OK", NULL, 0); return; }
    char eb[400], url[700]; url_enc(share_name, eb, sizeof eb); snprintf(url, sizeof url, REPO_URL "/issues/new?template=share-a-mod.yml&title=Mod%%3A%%20%s", eb); menu_open_path(url);
    dl_open(DL_INFO, 0, "Share a mod", "The form on GitHub and the folder with the .zip are open now.\n\nFill in the form and drag the .zip into the field for the file.", "OK", NULL, 0);
}
static void md_key(SDL_Scancode sc) {
    switch (sc) {
    case SDL_SCANCODE_UP: if (md_sel > 0) md_sel--; break;
    case SDL_SCANCODE_DOWN: if (md_sel + 1 < g_nmods) md_sel++; break;
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_SPACE: case SDL_SCANCODE_KP_ENTER: if (g_nmods && g_mods[md_sel].ok) md_toggle(md_sel); break;
    case SDL_SCANCODE_O: SDL_CreateDirectory(md_dir); menu_open_path(md_dir); break;
    case SDL_SCANCODE_E: mod_editor(); break;
    case SDL_SCANCODE_S: if (g_nmods) md_share(&g_mods[md_sel]); break;
    case SDL_SCANCODE_ESCAPE: md_close(); break;
    case SDL_SCANCODE_F4: md_close(); break;
    default: break;
    }
}
static void md_draw(void) {
    static UiRow rows[MODS_MAX]; static char lab[MODS_MAX][140], rt[MODS_MAX][60];
    char info[64]; snprintf(info, sizeof info, "%d loaded", rt_mods_active());
    if (!g_nmods) { static UiRow r = { "No mods yet. Put a mod's folder into the mods folder (O opens it) and restart.", NULL, 0, -1, 0, 1, 0, 0 };
        ui_list("Mods", info, &r, 1, 0, &md_top, "A mod is a folder with a mod.ini and its files (docs/MODS.md in the project folder says how to make one). Your ROM is never changed.", "E: mod editor    O: open the mods folder    Esc / B: close"); return; }
    for (int i = 0; i < g_nmods; i++) {
        ModInfo *m = &g_mods[i];
        snprintf(lab[i], sizeof lab[0], "%s%s%s", m->name, m->version[0] ? "  " : "", m->version);
        int now = m->enabled && m->ok;
        if (!m->ok) snprintf(rt[i], sizeof rt[0], "does not fit");
        else if (now != m->loaded && m->nfiles + m->nnew + m->nedits) snprintf(rt[i], sizeof rt[0], "after a restart");
        else if (m->loaded) { int f = m->nfiles + m->nnew + m->nedits; snprintf(rt[i], sizeof rt[0], m->problem[0] ? "%d file%s, a problem" : m->lost ? "%d file%s, %d taken over" : "%d file%s", f, f == 1 ? "" : "s", m->lost); }
        else rt[i][0] = 0;
        rows[i] = (UiRow){ lab[i], rt[i][0] ? rt[i] : NULL, 0, m->ok ? m->enabled : -1, 0, !m->ok, m->ok && (m->lost > 0 || m->problem[0]), 0 };
    }
    ModInfo *m = &g_mods[md_sel]; static char note[1100]; int n = 0;
    n += snprintf(note + n, sizeof note - n, "%s", m->desc[0] ? m->desc : "(no description)");
    if (m->author[0]) n += snprintf(note + n, sizeof note - n, "  By %s.", m->author);
    if (m->problem[0]) n += snprintf(note + n, sizeof note - n, "  %s", m->problem);
    if (m->lost) n += snprintf(note + n, sizeof note - n, "  %d of its files are changed by a mod later in the load order too (that one wins).", m->lost);
    if (m->nnew) n += snprintf(note + n, sizeof note - n, "  %d of its files %s new to the game.", m->nnew, m->nnew == 1 ? "is" : "are");
    if (m->ncells) n += snprintf(note + n, sizeof note - n, "  %d changes in tables, texts, scripts and sprites.", m->ncells);
    ui_list("Mods", info, rows, g_nmods, md_sel, &md_top, note, "Enter / A: on / off    E: editor    S: share    O: folder    Esc / B: close");
}
/* ---- Snapshots (save states, snapshot.h): <game>/snapshots/<save name>/slot1..8, auto1..3 and undo .dbzs. Taken and loaded between two frames,
   never while the game is writing its save (they wait for it). A snapshot never changes the save file; the game saves into it as it is now. ---- */
#define SN_SLOTS 8
#define SN_AUTO 3
#define SN_UNDO (SN_SLOTS + SN_AUTO)            /* "before the last load" */
#define SN_N (SN_UNDO + 1)
static int sn_open, sn_sel, sn_top, sn_have[SN_N], sn_pending = -1, sn_pending_load = -1, sn_pending_quiet; static SnapInfo sn_info[SN_N];
static unsigned sn_auto_frames;
static char toast_title[120], toast_body[600]; static Uint64 toast_until;
static void toast(const char *t, const char *b) { snprintf(toast_title, sizeof toast_title, "%s", t); snprintf(toast_body, sizeof toast_body, "%s", b); toast_until = SDL_GetTicksNS() + 3000000000ull; }
static void sn_dir(char *out, size_t n) { snprintf(out, n, "%ssnapshots/%s", base, save_stem()); }
static void sn_path(int e, char *out, size_t n) {
    char d[800]; sn_dir(d, sizeof d);
    if (e < SN_SLOTS) snprintf(out, n, "%s/slot%d.dbzs", d, e + 1); else if (e < SN_UNDO) snprintf(out, n, "%s/auto%d.dbzs", d, e - SN_SLOTS + 1); else snprintf(out, n, "%s/undo.dbzs", d);
}
static const char *sn_name(int e) {
    static char s[64];
    if (e < SN_SLOTS) snprintf(s, sizeof s, "Slot %d", e + 1); else if (e < SN_UNDO) snprintf(s, sizeof s, "Auto %d", e - SN_SLOTS + 1); else snprintf(s, sizeof s, "Undo load");
    return s;
}
static void sn_when(int e, char *out, size_t n) { time_t t = (time_t)sn_info[e].when; struct tm *tm = localtime(&t); if (tm) strftime(out, n, "%Y-%m-%d %H:%M:%S", tm); else snprintf(out, n, "?"); }
static void sn_when_short(int e, char *out, size_t n) {                      /* the list's right column: "12-11 16:32" (the year too when it is not this one) */
    time_t t = (time_t)sn_info[e].when, now = time(NULL); struct tm a = *localtime(&now), *tm = localtime(&t);
    if (!tm) { snprintf(out, n, "?"); return; } strftime(out, n, tm->tm_year == a.tm_year ? "%m-%d %H:%M" : "%Y-%m-%d", tm);
}
static void sn_scan_one(int e) { char p[1000]; sn_path(e, p, sizeof p); sn_have[e] = rt_snap_info(p, &sn_info[e]) == NULL; }
static void sn_scan(void) { for (int e = 0; e < SN_N; e++) sn_scan_one(e); }
static int sn_busy(void) { return rt_eeprom_idle_frames() < 30; }          /* the game is writing its save: a snapshot now would catch it half way */
static void sn_take(int e, int quiet) {
    if (e < 0 || e >= SN_N) return;
    if (sn_busy()) { sn_pending = e; sn_pending_quiet = quiet; if (!quiet) toast("Snapshot", "The game is saving: the snapshot is taken as soon as it has finished."); return; }
    char d[800], p[1000]; sn_dir(d, sizeof d); SDL_CreateDirectory(d); sn_path(e, p, sizeof p);
    const char *err = rt_snap_write(p, APP_VERSION, fb[0], fb[1]);
    sn_scan_one(e);
    if (err) { dl_open(DL_INFO, 0, "Snapshot", err, "OK", NULL, 0); return; }
    if (e < SN_SLOTS && g_set.snap_slot != e + 1) { g_set.snap_slot = e + 1; settings_save(); }
    if (!quiet) { char m[200]; snprintf(m, sizeof m, "The game as it is now is in %s. F7 loads it, Shift+F5 lists all snapshots.", sn_name(e)); toast("Snapshot taken", m); }
}
static void sn_load(int e, int force) {
    if (e < 0 || e >= SN_N) return;
    if (!sn_have[e]) { char m[200]; snprintf(m, sizeof m, "%s is empty. F5 takes a snapshot.", sn_name(e)); toast("Snapshots", m); return; }
    if (sn_busy()) { sn_pending_load = e; toast("Snapshot", "The game is saving: the snapshot is loaded as soon as it has finished."); return; }
    rt_eeprom_flush_now();                                                   /* the save file is up to date before the game changes under it */
    char d[800], p[1000], u[1000], un[1100]; sn_dir(d, sizeof d); SDL_CreateDirectory(d); sn_path(e, p, sizeof p); sn_path(SN_UNDO, u, sizeof u); snprintf(un, sizeof un, "%s.new", u);
    const char *werr = rt_snap_write(un, APP_VERSION, fb[0], fb[1]);       /* the game as it is now, for "Undo the last load" */
    char m[700]; int r = rt_snap_load(p, APP_VERSION, force, m, sizeof m); drawn_clock = ~0ull;      /* (also when paused: another picture now) */
    if (r) {
        remove(un);
        if (r == 2) { char q[900]; snprintf(q, sizeof q, "%s\n\nLoad it anyway? The game may show the files of the mods loaded now where the snapshot had others. Your save is not changed either way.", m); dl_open(DL_SNAPMODS, e, "Snapshot", q, "Load anyway", "Cancel", 1); }
        else dl_open(DL_INFO, 0, "Snapshot", m, "OK", NULL, 0);
        return;
    }
    if (!werr) { remove(u); rename(un, u); }
    if (rt_language != g_set.language && is_eu()) { g_set.language = rt_language; settings_save(); }   /* the snapshot's language (the game's texts in RAM are in it) */
    was_idle = 1; if (astream) SDL_ClearAudioStream(astream);
    sn_auto_frames = 0; sn_scan_one(SN_UNDO);
    if (e < SN_SLOTS && g_set.snap_slot != e + 1) { g_set.snap_slot = e + 1; settings_save(); }
    char w[40], t[300]; sn_when(e, w, sizeof w);
    snprintf(t, sizeof t, "%s (%s). %s", sn_name(e), w, e == SN_UNDO ? "Loading it again goes back." : "Game > Snapshots > Undo the last load goes back.");
    toast("Snapshot loaded", t); sync_menu();
}
static void sn_delete(int e) { char p[1000]; sn_path(e, p, sizeof p); remove(p); sn_scan_one(e); }
static void sn_frame(void) {                                                 /* after every frame the game ran */
    if (sn_pending >= 0 && !sn_busy()) { int e = sn_pending; sn_pending = -1; sn_take(e, sn_pending_quiet); }
    if (sn_pending_load >= 0 && !sn_busy()) { int e = sn_pending_load; sn_pending_load = -1; sn_load(e, 0); }
    if (g_set.snap_auto && ++sn_auto_frames >= (unsigned)g_set.snap_auto * 3600u) {   /* minutes of play at 60 frames a second */
        sn_auto_frames = 0; int e = SN_SLOTS; int64_t oldest = INT64_MAX;
        for (int k = SN_SLOTS; k < SN_UNDO; k++) { sn_scan_one(k); if (!sn_have[k]) { e = k; break; } if (sn_info[k].when < oldest) { oldest = sn_info[k].when; e = k; } }
        sn_take(e, 1);
    }
}
static const char *lang_name(int l) { static const char *const n[6] = { "?", "English", "French", "German", "Italian", "Spanish" }; return n[l >= 1 && l <= 5 ? l : 0]; }
static void sn_key(SDL_Scancode sc) {
    switch (sc) {
    case SDL_SCANCODE_UP: if (sn_sel > 0) sn_sel--; break;
    case SDL_SCANCODE_DOWN: if (sn_sel + 1 < SN_N) sn_sel++; break;
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_SPACE: case SDL_SCANCODE_KP_ENTER:
        if (sn_have[sn_sel]) { sn_open = 0; sn_load(sn_sel, 0); }
        else if (sn_sel < SN_SLOTS) sn_take(sn_sel, 0);
        break;
    case SDL_SCANCODE_S:
        if (sn_sel >= SN_SLOTS) break;
        if (sn_have[sn_sel]) { char w[40], m[300]; sn_when(sn_sel, w, sizeof w); snprintf(m, sizeof m, "Replace the snapshot in %s (made %s) with the game as it is now?", sn_name(sn_sel), w); dl_open(DL_SNAPSAVE, sn_sel, "Snapshot", m, "Replace", "Cancel", 1); }
        else sn_take(sn_sel, 0);
        break;
    case SDL_SCANCODE_DELETE: case SDL_SCANCODE_BACKSPACE:
        if (sn_have[sn_sel]) { char m[200]; snprintf(m, sizeof m, "Delete the snapshot in %s? (Your save file is not touched.)", sn_name(sn_sel)); dl_open(DL_SNAPDEL, sn_sel, "Snapshot", m, "Delete", "Cancel", 1); }
        break;
    case SDL_SCANCODE_O: { char d[800]; sn_dir(d, sizeof d); SDL_CreateDirectory(d); menu_open_path(d); break; }
    case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_F5: sn_open = 0; break;
    default: break;
    }
}
static void sn_draw(void) {
    static UiRow rows[SN_N]; static char lab[SN_N][120], rt[SN_N][60];
    for (int e = 0; e < SN_N; e++) {
        int quick = e < SN_SLOTS && e + 1 == g_set.snap_slot, bad = sn_have[e] && sn_info[e].other_format;
        snprintf(lab[e], sizeof lab[0], "%s%s", sn_name(e), quick ? " (F5)" : "");
        if (sn_have[e]) sn_when_short(e, rt[e], sizeof rt[0]); else snprintf(rt[e], sizeof rt[0], "empty");
        rows[e] = (UiRow){ lab[e], rt[e], 0, -1, 0, !sn_have[e] && e >= SN_SLOTS, bad, quick };
    }
    static char note[900]; int n = 0; const SnapInfo *s = &sn_info[sn_sel];
    if (!sn_have[sn_sel]) n += snprintf(note + n, sizeof note - n, "%s", sn_sel < SN_SLOTS ? "Empty. Enter / A or S takes a snapshot of the game as it is now." : sn_sel < SN_UNDO ? "Taken by itself every few minutes of play (Game > Snapshots)." : "Undo load: the game as it was before a snapshot was loaded (comes with the first load).");
    else {
        char w[40]; sn_when(sn_sel, w, sizeof w); unsigned long long sec = s->frames * 263ull * 355 * 6 / 33513982ull;
        n += snprintf(note + n, sizeof note - n, "%sTaken %s, %llu:%02llu:%02llu after the game was started.", sn_sel == SN_UNDO ? "The game as it was before the last load. " : sn_sel + 1 == g_set.snap_slot && sn_sel < SN_SLOTS ? "Quick slot (F5 takes, F7 loads). " : "", w, sec / 3600, sec / 60 % 60, sec % 60);
        if (s->other_format) n += snprintf(note + n, sizeof note - n, "  Made by version %s in another format: this version cannot load it.", s->version);
        else if (s->mods != rt_mods_fingerprint()) n += snprintf(note + n, sizeof note - n, "  Made with other mods than the ones loaded now.");
        if (s->language != rt_language && is_eu()) n += snprintf(note + n, sizeof note - n, "  In %s: loading it switches the game to %s.", lang_name(s->language), lang_name(s->language));
        n += snprintf(note + n, sizeof note - n, "  Loading it never changes your save file.");
    }
    ui_list("Snapshots", save_stem(), rows, SN_N, sn_sel, &sn_top, note,
            sn_sel < SN_SLOTS ? "Enter / A: load    S / Y: take here    Del: delete    O: folder    Esc / B: close" : "Enter / A: load    Del: delete    O: folder    Esc / B: close");
    if (sn_have[sn_sel]) ui_list_image(sn_info[sn_sel].preview, SNAP_PREV_W, SNAP_PREV_H);
}

static void handle(int id) {
    act_note(id);
    switch (id) {
    case MI_PAUSE: paused = !paused; break;
    case MI_TURBO: turbo = !turbo; break;
    case MI_MUTE: g_set.mute = !g_set.mute; break;
    case MI_RESET: if (menu_confirm(win, "Reset", "Restart the game? Anything that is not saved in the game is lost.")) { rt_eeprom_flush_now(); menu_relaunch(); running = 0; } break;
    case MI_SHOT: screenshot(); break;
    case MI_SAVE_EXPORT: {
        char out[1024], def[64]; time_t now = time(NULL); strftime(def, sizeof def, "dbz-save-%Y%m%d.sav", localtime(&now));
        if (menu_pick_file(win, 1, "Export the save file", def, out, sizeof out)) {
            const char *e = rt_eeprom_export(out);
            menu_message(win, "Export save file", e ? e : "The save file was exported.\nIt holds everything saved at a save point in the game.");
        }
        break; }
    case MI_SAVE_IMPORT: {
        char in[1024];
        if (menu_pick_file(win, 0, "Import a save file", NULL, in, sizeof in)) {
            if (!menu_confirm(win, "Import save file", "Replace your current save with this file?\nThe current save is backed up first (Game > Save backups...). The game restarts.")) break;
            rt_eeprom_flush_now(); bk_make("before-import");
            const char *e = rt_eeprom_import(in);
            if (e) menu_message(win, "Import save file", e); else { menu_relaunch(); running = 0; }
        }
        break; }
    case MI_BUG: bug_report(); break;
    case MI_UPDATE: check_update(); break;
    case MI_EXIT: running = 0; break;
    case MI_OPEN_GAME: menu_open_path(base); break;
    case MI_OPEN_SETTINGS: { char p[700]; snprintf(p, sizeof p, "%ssettings.ini", base); settings_save(); menu_open_path(p); break; }
    case MI_WEBSITE: menu_open_path(REPO_URL); break;
    case MI_DISCORD: menu_open_path(DISCORD_URL); break;
    case MI_UPD_AUTO: g_set.update_check = !g_set.update_check; break;
    case MI_CHEATS: ch_open = !ch_open; if (ch_open) { ed_open = 0; bk_open = 0; md_open = 0; sn_open = 0; ch_refilter(); } break;
    case MI_MODS: if (md_open) md_close(); else { md_open = 1; ed_open = 0; ch_open = 0; bk_open = 0; sn_open = 0; if (md_sel >= g_nmods) md_sel = 0; } break;
    case MI_MODEDIT: mod_editor(); break;
    case MI_BACKUPS: bk_open = !bk_open; if (bk_open) { ed_open = 0; ch_open = 0; md_open = 0; sn_open = 0; rt_eeprom_flush_now(); bk_scan(); } break;
    case MI_SNAPS: sn_open = !sn_open; if (sn_open) { ed_open = 0; ch_open = 0; md_open = 0; bk_open = 0; sn_scan(); if (sn_sel >= SN_N) sn_sel = 0; } break;
    case MI_SNAP_SAVE: sn_take(g_set.snap_slot - 1, 0); break;
    case MI_SNAP_LOAD: sn_scan(); sn_load(g_set.snap_slot - 1, 0); break;
    case MI_SNAP_UNDO: sn_scan(); if (sn_have[SN_UNDO]) sn_load(SN_UNDO, 0); else toast("Snapshots", "No snapshot was loaded yet, nothing to undo."); break;
    case MI_SNAP_AUTO: g_set.snap_auto = g_set.snap_auto ? 0 : 5; sn_auto_frames = 0; break;
    case MI_CHEATS_OFF: for (int i = 0; i < g_ncheats; i++) g_cheats[i].on = 0; cheats_save(); break;
    case MI_CONTROLS: ed_open = !ed_open; ed_wait = 0; if (ed_open) { ch_open = 0; bk_open = 0; md_open = 0; sn_open = 0; } if (!ed_open) controls_save(); break;
    case MI_ABOUT: { char vt[300] = "", vp[800], m[1400]; snprintf(vp, sizeof vp, "%sversion.txt", base); FILE *vf = fopen(vp, "r");
        if (vf) { size_t n = fread(vt, 1, sizeof vt - 1, vf); vt[n] = 0; fclose(vf); }
        snprintf(m, sizeof m, APP_TITLE " " APP_VERSION "\nGame code %.4s\n\nA native PC version of the Nintendo DS game, recompiled from your own ROM.\nNo game files are included.\n\nLicense: GNU GPL v3 or later (LICENSE and NOTICE in the project)\n%s\n" REPO_URL, ram + 0x3FFE00 + 0xC, vt);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "About", m, win); break; }
    case MI_SMOOTH: g_set.smooth = !g_set.smooth; apply_layout(0); break;
    case MI_STACKED: g_set.layout = LAYOUT_STACKED; apply_layout(1); break;
    case MI_SIDE: g_set.layout = LAYOUT_SIDE; apply_layout(1); break;
    case MI_WIDE: g_set.layout = LAYOUT_WIDE; apply_layout(1); break;
    case MI_WAUTO: g_set.wide_autohide = !g_set.wide_autohide; break;
    case MI_CLASSIC: case MI_RES1: g_set.res3d = 1; break;
    case MI_ENHANCED: if (g_set.res3d == 1) g_set.res3d = 4; break;
    case MI_RES2: g_set.res3d = 2; break;
    case MI_RES4: g_set.res3d = 4; break;
    case MI_RES8: g_set.res3d = 8; break;
    case MI_HDTEXT: g_set.hd_text = !g_set.hd_text; break;
    case MI_SWAP: g_set.swap_screens = !g_set.swap_screens; break;
    case MI_INTEGER: g_set.integer_scaling = !g_set.integer_scaling; apply_layout(0); break;
    case MI_FULL: set_fullscreen(!g_set.fullscreen); break;
    case MI_FPS: g_set.show_fps = !g_set.show_fps; break;
    case MI_PAUSE_BG: g_set.pause_unfocused = !g_set.pause_unfocused; break;
    default:
        if (id >= MI_WCORNER && id < MI_WCORNER + 4) { g_set.wide_corner = id - MI_WCORNER; break; }
        if (id >= MI_WSIZE && id < MI_WSIZE + 3) { static const int v[3] = { 25, 33, 50 }; g_set.wide_size = v[id - MI_WSIZE]; break; }
        if (id >= MI_WOP && id < MI_WOP + 4) { static const int v[4] = { 100, 75, 50, 25 }; g_set.wide_opacity = v[id - MI_WOP]; break; }
        if (id >= MI_SLOT1 && id <= MI_SLOT5) {
            int n = id - MI_SLOT1 + 1; if (n == g_set.save_slot) break;
            char m[200]; snprintf(m, sizeof m, "Switch to save slot %d?\nThe game restarts: anything not saved at a save point in the game is lost.", n);
            if (menu_confirm(win, "Save slot", m)) { rt_eeprom_flush_now(); g_set.save_slot = n; settings_save(); menu_relaunch(); running = 0; }
            break;
        }
        if (id >= MI_LANG1 && id < MI_LANG1 + 5) {
            int l = id - MI_LANG1 + 1;
            if (!is_eu()) { menu_message(win, "Language", "The USA release only has English. The European release has English, French, German, Italian and Spanish (run the installer again with the European ROM)."); break; }
            if (l == g_set.language) break;
            /* the game loads its texts once per language: changing the language byte while it runs garbles them, so a new language needs a restart */
            if (menu_confirm(win, "Language", "The game restarts to switch the language. Anything that is not saved in the game is lost. Restart now?")) { rt_eeprom_flush_now(); g_set.language = l; settings_save(); menu_relaunch(); running = 0; }
            break;
        }
        if (id >= MI_VOL0 && id < MI_VOL0 + 5) { static const int v[5] = { 100, 75, 50, 25, 0 }; g_set.volume = v[id - MI_VOL0]; g_set.mute = 0; }
        else if (id >= MI_SIZE1 && id < MI_SIZE1 + 6) { g_set.window_scale = sizes[id - MI_SIZE1]; apply_layout(1); }
        break;
    }
    sync_menu(); audio_apply(); settings_save();
}

static uint16_t poll_keys(uint16_t *ext) {
    const bool *k = SDL_GetKeyboardState(NULL); uint16_t keys = 0; *ext = 0;
    int down[K_COUNT];
    for (int i = 0; i < K_COUNT; i++) down[i] = k[k_scancode[i]] || (pad && k_pad[i] >= 0 && SDL_GetGamepadButton(pad, (SDL_GamepadButton)k_pad[i]));
    if (pad) {                                                   /* the left stick works as the D-pad */
        int ax = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX), ay = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
        if (ax > 16000) down[K_RIGHT] = 1; if (ax < -16000) down[K_LEFT] = 1; if (ay > 16000) down[K_DOWN] = 1; if (ay < -16000) down[K_UP] = 1;
    }
    for (int i = 0; i < K_X; i++) if (down[i]) keys |= (uint16_t)(1 << i);
    if (down[K_X]) *ext |= 1; if (down[K_Y]) *ext |= 2;
    return keys;
}

/* ------------------------------------------------------------ controls editor ---- */
/* What the DS buttons do in this game (shown next to the name) */
static const char *const ed_sub[K_COUNT] = { "confirm, attack", "back, cancel", "", "menu", "", "", "", "", "", "", "", "" };
static const char *const ed_label[K_COUNT] = { "A", "B", "Select", "Start", "D-pad Right", "D-pad Left", "D-pad Up", "D-pad Down", "R", "L", "X", "Y" };
static const char *key_name(int sc) {                                  /* the key's name on this keyboard's layout (a German keyboard's Z, not the US Y) */
    const char *n = SDL_GetKeyName(SDL_GetKeyFromScancode((SDL_Scancode)sc, SDL_KMOD_NONE, false));
    return n && *n ? n : SDL_GetScancodeName((SDL_Scancode)sc);
}
static const char *pad_name(int b) {                                   /* readable gamepad button names (Xbox labels, as SDL uses them) */
    switch (b) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return "A (bottom)"; case SDL_GAMEPAD_BUTTON_EAST: return "B (right)";
    case SDL_GAMEPAD_BUTTON_WEST: return "X (left)"; case SDL_GAMEPAD_BUTTON_NORTH: return "Y (top)";
    case SDL_GAMEPAD_BUTTON_BACK: return "Back / Select"; case SDL_GAMEPAD_BUTTON_START: return "Start"; case SDL_GAMEPAD_BUTTON_GUIDE: return "Guide";
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return "Left stick press"; case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return "Right stick press";
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return "Left shoulder (LB)"; case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return "Right shoulder (RB)";
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return "D-pad Up"; case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return "D-pad Down";
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return "D-pad Left"; case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return "D-pad Right";
    case SDL_GAMEPAD_BUTTON_MISC1: return "Share / Capture"; case SDL_GAMEPAD_BUTTON_TOUCHPAD: return "Touchpad";
    default: { const char *n = SDL_GetGamepadStringForButton((SDL_GamepadButton)b); return n ? n : "?"; }
    }
}
/* keys the window itself uses: they cannot be a DS button too */
static const char *ed_reserved(SDL_Scancode sc) {
    switch (sc) {
    case SDL_SCANCODE_ESCAPE: return "Esc (it closes windows / cancels)";
    case SDL_SCANCODE_TAB: return "Tab (fast forward)";
    case SDL_SCANCODE_P: return "P (pause)";
    case SDL_SCANCODE_M: return "M (mute)";
    default: if (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F12) return "the F keys (the window's shortcuts)"; return NULL;
    }
}
static void ed_set(int dev, int v) {                                   /* dev 0: keyboard scancode, 1: gamepad button. A binding another button had is swapped. */
    int r = ed_row, *tab = dev ? k_pad : k_scancode, old = tab[r];
    ed_msg[0] = 0;
    for (int i = 0; i < K_COUNT; i++) if (i != r && tab[i] == v) {
        tab[i] = old;
        snprintf(ed_msg, sizeof ed_msg, "%s was on %s: the two were swapped (%s is now %s).", dev ? pad_name(v) : key_name(v), ed_label[i], ed_label[i],
                 old < 0 ? "-" : dev ? pad_name(old) : key_name(old));
    }
    tab[r] = v; ed_col = dev; ed_wait = 0; ed_flash = r; controls_save();
    if (ed_all) { if (r + 1 < K_COUNT) { ed_row = r + 1; ed_wait = 1; } else { ed_all = 0; if (!ed_msg[0]) snprintf(ed_msg, sizeof ed_msg, "All buttons are set."); } }
}
static void ed_key(SDL_Scancode sc) {
    if (ed_wait) {                                                       /* waiting: the key pressed becomes the keyboard key of this row */
        if (sc == SDL_SCANCODE_ESCAPE) { ed_wait = 0; ed_all = 0; snprintf(ed_msg, sizeof ed_msg, "Cancelled."); return; }
        const char *why = ed_reserved(sc);
        if (why) { snprintf(ed_msg, sizeof ed_msg, "That key is taken by the window: %s. Press another one.", why); return; }
        ed_set(0, sc); return;
    }
    ed_msg[0] = 0;
    switch (sc) {
    case SDL_SCANCODE_UP: ed_row = (ed_row + K_COUNT - 1) % K_COUNT; break;
    case SDL_SCANCODE_DOWN: ed_row = (ed_row + 1) % K_COUNT; break;
    case SDL_SCANCODE_LEFT: case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_TAB: ed_col = !ed_col; break;
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_SPACE: case SDL_SCANCODE_KP_ENTER: ed_wait = 1; break;
    case SDL_SCANCODE_DELETE: case SDL_SCANCODE_BACKSPACE:
        if (ed_col) { k_pad[ed_row] = -1; ed_flash = ed_row; controls_save(); }
        else snprintf(ed_msg, sizeof ed_msg, "Every DS button needs a key; a gamepad button can be cleared.");
        break;
    case SDL_SCANCODE_A: ed_all = 1; ed_row = 0; ed_wait = 1; snprintf(ed_msg, sizeof ed_msg, "Setting all buttons from the top: press the key or gamepad button for each one (Esc stops)."); break;
    case SDL_SCANCODE_R: controls_reset(ed_row); ed_flash = ed_row; controls_save(); break;
    case SDL_SCANCODE_D: for (int i = 0; i < K_COUNT; i++) controls_reset(i); controls_save(); ed_flash = -1; snprintf(ed_msg, sizeof ed_msg, "Every button is back to its default."); break;
    case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_F1: ed_open = 0; ed_all = 0; controls_save(); break;
    default: break;
    }
}
static void ed_pad(int b) {
    if (ed_wait) {                                                       /* waiting: the gamepad button pressed becomes this row's pad button */
        if (b == SDL_GAMEPAD_BUTTON_GUIDE) { ed_wait = 0; ed_all = 0; return; }
        ed_set(1, b); return;
    }
    switch (b) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP: ed_key(SDL_SCANCODE_UP); break;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: ed_key(SDL_SCANCODE_DOWN); break;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: ed_key(SDL_SCANCODE_TAB); break;
    case SDL_GAMEPAD_BUTTON_SOUTH: ed_col = 1; ed_key(SDL_SCANCODE_RETURN); break;
    case SDL_GAMEPAD_BUTTON_WEST: ed_key(SDL_SCANCODE_R); break;
    case SDL_GAMEPAD_BUTTON_NORTH: ed_key(SDL_SCANCODE_DELETE); break;
    case SDL_GAMEPAD_BUTTON_EAST: case SDL_GAMEPAD_BUTTON_START: ed_key(SDL_SCANCODE_ESCAPE); break;
    default: break;
    }
}
static void ed_draw(void) {
    static char cell[K_COUNT][2][64]; static const char *cp[K_COUNT][2];
    for (int i = 0; i < K_COUNT; i++) {
        const char *kn = key_name(k_scancode[i]), *pn = k_pad[i] < 0 ? NULL : SDL_GetGamepadStringForButton((SDL_GamepadButton)k_pad[i]);
        snprintf(cell[i][0], sizeof cell[0][0], "%s", kn && *kn ? kn : "-");
        snprintf(cell[i][1], sizeof cell[0][1], "%s", pn ? pad_name(k_pad[i]) : "-");
        cp[i][0] = cell[i][0]; cp[i][1] = cell[i][1];
    }
    static const char *const heads[3] = { "DS button", "Keyboard", "Gamepad" };
    static char dup[300]; dup[0] = 0;                                    /* two DS buttons on one key / pad button: say so */
    for (int i = 0; i < K_COUNT && !dup[0]; i++) for (int j = i + 1; j < K_COUNT && !dup[0]; j++) {
        if (k_scancode[i] == k_scancode[j]) snprintf(dup, sizeof dup, "%s and %s are both on the key %s: choose another key for one of them.", ed_label[i], ed_label[j], cell[i][0]);
        else if (k_pad[i] >= 0 && k_pad[i] == k_pad[j]) snprintf(dup, sizeof dup, "%s and %s are both on the gamepad button %s: choose another one for one of them.", ed_label[i], ed_label[j], cell[i][1]);
    }
    const char *note = ed_msg[0] ? ed_msg : ed_wait ? "Press a key for the keyboard or a gamepad button for the gamepad (Esc cancels)." : dup[0] ? dup : NULL;
    ui_table("Controls", heads, ed_label, ed_sub, (const char *const (*)[2])cp, K_COUNT, ed_row, ed_col, ed_wait, ed_flash, &ed_top, note,
             "Enter: change   A: set all   R / D: default   Del: clear   Esc: close");
}

int main(int argc, char **argv) {
    const char *bp = SDL_GetBasePath(); snprintf(base, sizeof base, "%s", bp ? bp : "./");
    settings_load(base); controls_load(base);
    if (argc >= 3) { snprintf(datadir, sizeof datadir, "%s", argv[1]); snprintf(rompath, sizeof rompath, "%s", argv[2]); }
    else {
        snprintf(datadir, sizeof datadir, "%sdata", base);
        if (!exists(datadir)) snprintf(datadir, sizeof datadir, "%s../extracted", base);            /* development tree: build\dbz.exe */
        if (g_set.rom[0]) snprintf(rompath, sizeof rompath, "%s", g_set.rom);
        else {
            char dir[700]; snprintf(dir, sizeof dir, "%s../rom", base); int n = 0; char **f = SDL_GlobDirectory(dir, "*.nds", SDL_GLOB_CASEINSENSITIVE, &n);
            char want[4] = { 0 }; { char hp[800]; snprintf(hp, sizeof hp, "%s/header.bin", datadir); FILE *h = fopen(hp, "rb"); if (h) { fseek(h, 0xC, SEEK_SET); if (fread(want, 1, 4, h) != 4) want[0] = 0; fclose(h); } }
            rompath[0] = 0;                                                  /* several ROMs in the folder: take the one of the same release as the built game (EU / USA) */
            for (int i = 0; f && i < n; i++) { char p2[800], c[4] = { 0 }; snprintf(p2, sizeof p2, "%s/%s", dir, f[i]);
                FILE *r = fopen(p2, "rb"); if (r) { fseek(r, 0xC, SEEK_SET); if (fread(c, 1, 4, r) != 4) c[0] = 0; fclose(r); }
                if (!rompath[0] || !memcmp(c, want, 4)) snprintf(rompath, sizeof rompath, "%s", p2); if (!memcmp(c, want, 4)) break; }
            SDL_free(f);
        }
    }
    snprintf(savepath, sizeof savepath, "%s", argc > 3 ? argv[3] : "");
    if (!savepath[0]) { if (g_set.save_slot <= 1) snprintf(savepath, sizeof savepath, "%sdbz.sav", base); else snprintf(savepath, sizeof savepath, "%sdbz-slot%d.sav", base, g_set.save_slot); }
    if (!rompath[0] || !exists(rompath)) fail("No ROM found.\nPut your Dragon Ball Z - Attack of the Saiyans (EU or USA) .nds file into the rom folder, or run the installer.");

    { char fd[800]; snprintf(fd, sizeof fd, "%s", datadir); rt_text_set_datadir(fd); }
    load(datadir, "arm9.bin", ram, 0x400000);
    load(datadir, "arm7.bin", ram + 0x380000, 0x80000);
    load(datadir, "header.bin", ram + 0x3FFE00, 0x200);
    uint32_t chip = 0x00000FC2; memcpy(ram + 0x3FF800, &chip, 4); memcpy(ram + 0x3FFC00, &chip, 4);
    uint16_t boot = 1; memcpy(ram + 0x3FFC40, &boot, 2);
    FILE *rom = fopen(rompath, "rb"); if (!rom) fail("The ROM file cannot be opened.");
    { char rc[4] = { 0 }; if (fread(rc, 1, 4, (fseek(rom, 0xC, SEEK_SET), rom)) == 4 && memcmp(rc, ram + 0x3FFE00 + 0xC, 4)) {     /* the game was built from another release than this ROM */
        char m[300]; snprintf(m, sizeof m, "This ROM is %.4s, but the game in the data folder was built from %.4s.\nRun the installer again with this ROM (a USA and a Europe game each need their own folder).", rc, ram + 0x3FFE00 + 0xC); fail(m); }
      fseek(rom, 0, SEEK_SET); }
    rt_card_set_rom(rom);
    snprintf(md_dir, sizeof md_dir, "%smods", base); SDL_CreateDirectory(md_dir);
    { char code[5] = { 0 }; memcpy(code, ram + 0x3FFE00 + 0xC, 4);           /* mods: their files over the ROM's (read once, before the game starts) */
      md_builtin(); rt_mods_scan(md_dir, code, APP_VERSION, g_set.mods_off); rt_mods_apply(rom); }
    wramcnt = 3;
    rt_eeprom_init(savepath);
    rt_language = memcmp(ram + 0x3FFE00 + 0xC, "BRPP", 4) ? 1 : g_set.language;     /* only the European release has more than English */
    arm9_init(); arm7_init();

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 3; }
    int lw, lh; layout_size(&lw, &lh);
    win = SDL_CreateWindow(APP_TITLE " v" APP_VERSION, lw * g_set.window_scale, lh * g_set.window_scale, SDL_WINDOW_RESIZABLE);
    ren = win ? SDL_CreateRenderer(win, NULL) : NULL;
    if (!ren) { fprintf(stderr, "window/renderer: %s\n", SDL_GetError()); return 3; }
    menu_init(win); ui_init(ren, win);
    for (int i = 0; i < 2; i++) tex[i] = SDL_CreateTexture(ren, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, 256, 192);
    audio_open();
    apply_layout(1); sync_menu(); ch_load(); bk_make("start");
    { char sp[800], buf[400] = { 0 }; snprintf(sp, sizeof sp, "%s../update/status.txt", base); FILE *f = fopen(sp, "r");      /* an update that failed while the game was closed */
      if (f) { size_t n = fread(buf, 1, sizeof buf - 1, f); fclose(f); buf[n] = 0;
        if (!strncmp(buf, "error\n", 6)) { char *t = strchr(buf + 6, '\n'); if (t) { t++; t[strcspn(t, "\r\n")] = 0; char m[500]; snprintf(m, sizeof m, "The last update did not finish:\n%s\n\nThe game was started with the files you had. Details: update/update.log", t); menu_message(win, "Update", m); } SDL_RemovePath(sp); } } }
    if (g_set.update_check && argc < 3) upd_start(); else SDL_SetAtomicInt(&upd_state, 3);
    if (g_set.fullscreen) set_fullscreen(1);

    const Uint64 frame_ns = 1000000000ull * 263 * 355 * 6 / 33513982ull;   /* 59.8261 Hz: 263 lines x 355 dots x 6 cycles at 33.514 MHz */
    Uint64 next = SDL_GetTicksNS(), fps_t = next; unsigned fps_n = 0, save_tick = 0;
    while (running) {
        { static unsigned t; if (upd_job == 1 && ++t % 60 == 0) upd_poll(); }
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            switch (ev.type) {
            case SDL_EVENT_QUIT: running = 0; break;
            case SDL_EVENT_RENDER_TARGETS_RESET: case SDL_EVENT_RENDER_DEVICE_RESET: drawn_clock = ~0ull; break;      /* the textures are empty now */
            case SDL_EVENT_WINDOW_FOCUS_LOST: focused = 0; break;
            case SDL_EVENT_WINDOW_FOCUS_GAINED: focused = 1; break;
            case SDL_EVENT_GAMEPAD_ADDED: if (!pad) pad = SDL_OpenGamepad(ev.gdevice.which); break;
            case SDL_EVENT_GAMEPAD_REMOVED: if (pad && SDL_GetGamepadID(pad) == ev.gdevice.which) { SDL_CloseGamepad(pad); pad = NULL; } break;
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
                int b = ev.gbutton.button;
                SDL_Scancode as = b == SDL_GAMEPAD_BUTTON_DPAD_UP ? SDL_SCANCODE_UP : b == SDL_GAMEPAD_BUTTON_DPAD_DOWN ? SDL_SCANCODE_DOWN : b == SDL_GAMEPAD_BUTTON_DPAD_LEFT ? SDL_SCANCODE_LEFT : b == SDL_GAMEPAD_BUTTON_DPAD_RIGHT ? SDL_SCANCODE_RIGHT
                                : b == SDL_GAMEPAD_BUTTON_SOUTH ? SDL_SCANCODE_RETURN : b == SDL_GAMEPAD_BUTTON_EAST ? SDL_SCANCODE_ESCAPE : b == SDL_GAMEPAD_BUTTON_NORTH ? SDL_SCANCODE_S : SDL_SCANCODE_UNKNOWN;
                if (dl_kind) dl_key(as);
                else if (ed_open) ed_pad(b);
                else if (ch_open) ch_key(as);
                else if (bk_open) bk_key(as);
                else if (md_open) md_key(as);
                else if (sn_open) sn_key(as);
                break; }
            case SDL_EVENT_MOUSE_WHEEL:
                if (dl_kind) break;
                { int d = ev.wheel.y > 0 ? -1 : ev.wheel.y < 0 ? 1 : 0; for (int r = 0; r < 3 && d; r++) { if (ch_open) ch_key(d < 0 ? SDL_SCANCODE_UP : SDL_SCANCODE_DOWN); else if (bk_open) bk_key(d < 0 ? SDL_SCANCODE_UP : SDL_SCANCODE_DOWN); else if (md_open) md_key(d < 0 ? SDL_SCANCODE_UP : SDL_SCANCODE_DOWN); else if (sn_open) sn_key(d < 0 ? SDL_SCANCODE_UP : SDL_SCANCODE_DOWN); else if (ed_open && !ed_wait) ed_key(d < 0 ? SDL_SCANCODE_UP : SDL_SCANCODE_DOWN); } }
                break;
            case SDL_EVENT_KEY_DOWN:
                if (ev.key.repeat && !((ed_open && !ed_wait) || ch_open || bk_open || md_open || sn_open || dl_kind)) break;
                if (dl_kind) { dl_key(ev.key.scancode); break; }
                if (ed_open) { ed_key(ev.key.scancode); break; }
                if (ch_open) { ch_key(ev.key.scancode); break; }
                if (bk_open) { bk_key(ev.key.scancode); break; }
                if (md_open) { md_key(ev.key.scancode); break; }
                if (sn_open) { sn_key(ev.key.scancode); break; }
                switch (ev.key.scancode) {
                case SDL_SCANCODE_P: handle(MI_PAUSE); break;
                case SDL_SCANCODE_TAB: handle(MI_TURBO); break;
                case SDL_SCANCODE_M: handle(MI_MUTE); break;
                case SDL_SCANCODE_F1: handle(MI_CONTROLS); break;
                case SDL_SCANCODE_F2: handle(g_set.layout == LAYOUT_STACKED ? MI_SIDE : g_set.layout == LAYOUT_SIDE ? MI_WIDE : MI_STACKED); break;
                case SDL_SCANCODE_F3: { int i = 0; while (i < 5 && sizes[i] != g_set.window_scale) i++; handle(MI_SIZE1 + (i + 1) % 6); break; }
                case SDL_SCANCODE_F4: handle((ev.key.mod & SDL_KMOD_SHIFT) ? MI_MODS : MI_CHEATS); break;
                case SDL_SCANCODE_F5: if (ev.key.mod & SDL_KMOD_CTRL) handle(MI_LANG1 + g_set.language % 5); else handle((ev.key.mod & SDL_KMOD_SHIFT) ? MI_SNAPS : MI_SNAP_SAVE); break;   /* Ctrl+F5: next language (European release) */
                case SDL_SCANCODE_F6: handle(MI_UPDATE); break;
                case SDL_SCANCODE_F7: handle((ev.key.mod & SDL_KMOD_CTRL) ? MI_DISCORD : MI_SNAP_LOAD); break;
                case SDL_SCANCODE_F8: handle(MI_BACKUPS); break;
                case SDL_SCANCODE_F10: handle(MI_BUG); break;
                case SDL_SCANCODE_F9: handle(MI_SWAP); break;
                case SDL_SCANCODE_F11: handle(MI_FULL); break;
                case SDL_SCANCODE_F12: handle(MI_SHOT); break;
                case SDL_SCANCODE_ESCAPE: if (g_set.fullscreen) handle(MI_FULL); break;
                case SDL_SCANCODE_R: if (ev.key.mod & SDL_KMOD_CTRL) handle(MI_RESET); break;
                default: break;
                }
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP: case SDL_EVENT_MOUSE_MOTION: {
                upd_wx = ev.type == SDL_EVENT_MOUSE_MOTION ? ev.motion.x : ev.button.x; upd_wy = ev.type == SDL_EVENT_MOUSE_MOTION ? ev.motion.y : ev.button.y;
                if (!dl_kind && !ch_open && !bk_open && !md_open && !sn_open && !ed_open && ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button == SDL_BUTTON_LEFT && upd_banner_click(upd_wx, upd_wy)) break;
                if (dl_kind || ch_open || bk_open || md_open || sn_open || ed_open) {                  /* the window's panels take the mouse (window coordinates) */
                    float wx = ev.type == SDL_EVENT_MOUSE_MOTION ? ev.motion.x : ev.button.x, wy = ev.type == SDL_EVENT_MOUSE_MOTION ? ev.motion.y : ev.button.y;
                    int click = ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button == SDL_BUTTON_LEFT;
                    if (dl_kind) { int b = ui_button_at(wx, wy); if (b >= 0) { dl_sel = b; if (click) dl_answer(b); } }
                    else { int r = ui_row_at(wx, wy);
                        if (r >= 0 && ch_open && r < ch_nvis) { if (click) { ch_sel = r; ch_choose(ch_vis[r]); } }
                        else if (r >= 0 && bk_open && r < bk_n) { if (click) { bk_sel = r; bk_key(SDL_SCANCODE_RETURN); } }
                        else if (r >= 0 && md_open && r < g_nmods) { if (click) { md_sel = r; md_key(SDL_SCANCODE_RETURN); } }
                        else if (r >= 0 && sn_open && r < SN_N) { if (click) { sn_sel = r; sn_key(SDL_SCANCODE_RETURN); } }
                        else if (ed_open && !ed_wait) { int er, ec; if (ui_cell_at(wx, wy, &er, &ec) && er < K_COUNT) { ed_row = er; if (ec >= 0) ed_col = ec; if (click && ec >= 0) { ed_msg[0] = 0; ed_wait = 1; } } else if (click && !ui_inside(wx, wy)) ed_key(SDL_SCANCODE_ESCAPE); }
                        else if (click && !ui_inside(wx, wy)) { if (ch_open) handle(MI_CHEATS); else if (bk_open) bk_open = 0; else if (md_open) md_close(); else if (sn_open) sn_open = 0; else if (ed_open && !ed_wait) ed_key(SDL_SCANCODE_ESCAPE); } }
                    mouse = 0; break;
                }
                SDL_ConvertEventToRenderCoordinates(ren, &ev);
                float x = ev.type == SDL_EVENT_MOUSE_MOTION ? ev.motion.x : ev.button.x, y = ev.type == SDL_EVENT_MOUSE_MOTION ? ev.motion.y : ev.button.y;
                SDL_FRect t, b; screen_rects(&t, &b);
                if (!ed_open && !ch_open && ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button == SDL_BUTTON_LEFT && x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h) mouse = 1;
                if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_LEFT) mouse = 0;
                last_mouse_ns = SDL_GetTicksNS();
                int tx = (int)((x - b.x) * 256.0f / b.w), ty = (int)((y - b.y) * 192.0f / b.h);
                if (tx < 0) tx = 0; if (tx > 255) tx = 255; if (ty < 0) ty = 0; if (ty > 191) ty = 191;
                touch_x = tx; touch_y = ty;
                break; }
            default: break;
            }
        }
        for (int id; (id = menu_poll()); ) handle(id);
        if (!running) break;
        int idle = paused || ed_open || ch_open || bk_open || md_open || sn_open || dl_kind || (g_set.pause_unfocused && !focused);
        touch_down = mouse && !idle;
        if (idle && !paused) was_idle = 1;
        Uint64 work_t0 = SDL_GetTicksNS();
        static Uint64 shown_ns; const int show_it = idle || !turbo || work_t0 - shown_ns >= frame_ns;      /* fast forward: only as many pictures as the eye and the screen can take */
        if (show_it) shown_ns = work_t0;
        if (!idle) {
            uint16_t ext; host_keys = poll_keys(&ext);
            { static uint16_t mk, me; if (was_idle) { mk = host_keys; me = ext; was_idle = 0; }   /* a key or button still held from a panel (the Enter that closed it) reaches the game only after it is let go */
              mk &= host_keys; me &= ext; host_keys &= (uint16_t)~mk; ext &= (uint16_t)~me; }
            host_ext = ext;
            { if (g_set.res3d != ar_last) { ar_last = g_set.res3d; ar_cap = g_set.res3d; ar_slow = ar_fast = 0; ar_wait = 600; }
              gx_scale = ar_cap < g_set.res3d ? ar_cap : g_set.res3d; }
            gx_smooth = 0;  /* smooth textures are switched off for now: the DS look of the sprites is kept */ rt_hd_text = g_set.hd_text;
            run_frame(); rt_eeprom_frame(); cheats_apply();
            sn_frame();
            { int l = cheats_language_tick(g_set.language); if (l != g_set.language) { g_set.language = rt_language = l; settings_save(); sync_menu(); } }
            if (++save_tick >= 30) { save_tick = 0; rt_eeprom_flush(); }           /* written once the game has finished its save (rt_eeprom_flush waits for it) */
            { static int told; if (rt_save_refused && !told && !dl_kind) { told = 1;
                dl_open(DL_REFUSED, 0, "Your save was protected", "The game just wrote a save that came out broken (its checksums do not match), so it was NOT written over your save file: the last good save on disk is kept, and nothing is lost that was saved before.\n\nThis can come from a cheat. Turn all cheats off now? (The refused save is kept as a .refused file for a bug report.)", "Turn cheats off", "Keep them", 0); } }
        }
        audio_pump(idle);
        if (!show_it) { rt_text_begin_frame(); fps_n++; continue; }                    /* (the HD text keeps its books every frame) */
        const int fresh = machine_clock != drawn_clock;                                /* paused or in a panel: the game's picture is still the same */
        if (fresh) { drawn_clock = machine_clock; rt_render_screens(fb[0], fb[1]); }
        if (!idle && !turbo && g_set.res3d > 1) {
            Uint64 work = SDL_GetTicksNS() - work_t0;
            if (work > frame_ns * 9 / 10) { ar_slow++; ar_fast = 0; } else if (work < frame_ns * 45 / 100) { ar_fast++; ar_slow = 0; } else { if (ar_slow > 0) ar_slow--; ar_fast = 0; }
            if (ar_slow >= 20 && ar_cap > 2) { ar_cap = gx_scale > 2 ? gx_scale / 2 : 2; ar_slow = 0; if (ar_wait < 7200) ar_wait *= 2; }
            else if (ar_fast >= ar_wait && ar_cap < g_set.res3d) { ar_cap *= 2; ar_fast = 0; }
        }
        if (fresh) for (int i = 0; i < 2; i++) SDL_UpdateTexture(tex[i], NULL, fb[i], 256 * 4);
        SDL_Texture *show[2] = { tex[0], tex[1] };
        for (int sc = 0; sc < 2; sc++) if (rt_hires_has[sc]) {                       /* Enhanced: this screen at hi-res (3D layer and / or HD text) */
            int hw = 256 * rt_hires_scale, hh = 192 * rt_hires_scale;
            if (!texhi[sc] || texhi_w[sc] != hw || texhi_h[sc] != hh) { if (texhi[sc]) SDL_DestroyTexture(texhi[sc]); texhi[sc] = SDL_CreateTexture(ren, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, hw, hh); texhi_w[sc] = hw; texhi_h[sc] = hh; }
            if (texhi[sc]) { SDL_SetTextureScaleMode(texhi[sc], g_set.smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_PIXELART); if (fresh) SDL_UpdateTexture(texhi[sc], NULL, rt_hires_buf[sc], hw * 4); show[sc] = texhi[sc]; }
        }
        SDL_SetRenderDrawColor(ren, 22, 22, 25, 255); SDL_RenderClear(ren);
        SDL_FRect t, b; screen_rects(&t, &b);
        for (int i = 0; i < 2; i++) { SDL_SetTextureBlendMode(show[i], SDL_BLENDMODE_BLEND); SDL_SetTextureAlphaMod(show[i], 255); }
        if (small_screen >= 0) {                                                       /* widescreen: the big screen first, the small one on top with its opacity */
            int hide = g_set.wide_autohide && !mouse && SDL_GetTicksNS() - last_mouse_ns > 3000000000ull;
            SDL_RenderTexture(ren, show[1 - small_screen], NULL, small_screen ? &t : &b);
            if (!hide) { SDL_SetTextureAlphaMod(show[small_screen], (Uint8)(g_set.wide_opacity * 255 / 100)); SDL_RenderTexture(ren, show[small_screen], NULL, small_screen ? &b : &t); }
        } else { SDL_RenderTexture(ren, show[0], NULL, &t); SDL_RenderTexture(ren, show[1], NULL, &b); }
        if (ed_open) ed_draw();
        if (ch_open) ch_draw();
        if (bk_open) bk_draw();
        if (md_open) md_draw();
        if (sn_open) sn_draw();
        if (dl_kind) { const char *bt[3] = { dl_btn_text(0), dl_n > 1 ? dl_btn_text(1) : NULL, dl_n > 2 ? dl_btn_text(2) : NULL }; ui_dialog(dl_title, dl_text, bt, dl_n, dl_sel); }
        if (!ed_open && !ch_open && !bk_open && !md_open && !sn_open && !dl_kind) { if (SDL_GetTicksNS() < toast_until) ui_banner(toast_title, toast_body, -1, 0, 0); else upd_draw(); }
        ui_present();
        SDL_RenderPresent(ren);
        if (turbo && !idle) next = SDL_GetTicksNS();                                  /* fast forward: no pacing */
        else { next += frame_ns; Uint64 now = SDL_GetTicksNS(); if (next > now) SDL_DelayPrecise(next - now); else if (now - next > 4 * frame_ns) next = now; }
        fps_n++;
        if (SDL_GetTicksNS() - fps_t >= 1000000000ull) {
            char tt[160]; if (g_set.show_fps) snprintf(tt, sizeof tt, APP_TITLE " v" APP_VERSION "  [%u fps%s]", fps_n, turbo ? ", fast forward" : ""); else snprintf(tt, sizeof tt, "%s", APP_TITLE " v" APP_VERSION);
            if (paused) strncat(tt, " - paused", sizeof tt - strlen(tt) - 1);
            SDL_SetWindowTitle(win, tt); fps_n = 0; fps_t = SDL_GetTicksNS();
        }
    }
    settings_save(); rt_eeprom_flush_now();
    SDL_Quit();
    return 0;
}
