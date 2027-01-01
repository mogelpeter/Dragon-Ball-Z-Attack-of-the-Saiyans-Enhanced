/* The window's menu bar (Windows, dark): every setting in one place. The frontend owns the settings; this file only builds the menu,
   reports which item was chosen and shows check marks. Elsewhere the functions do nothing. GPL-3.0-or-later. */
#pragma once
#include <SDL3/SDL.h>
#include <stddef.h>

enum {
    MI_NONE = 0,
    MI_PAUSE = 100, MI_TURBO, MI_RESET, MI_MUTE, MI_SHOT, MI_EXIT, MI_OPEN_GAME, MI_SAVE_EXPORT, MI_SAVE_IMPORT,
    MI_VOL0 = 110,                                  /* + 0..4: 100, 75, 50, 25, 0 % */
    MI_CLASSIC = 120, MI_ENHANCED, MI_RES1, MI_RES2, MI_RES4, MI_SMOOTH, MI_RES8, MI_TEXSMOOTH,
    MI_STACKED = 130, MI_SIDE, MI_WIDE, MI_SWAP, MI_INTEGER, MI_FULL,
    MI_SIZE1 = 140, MI_SIZE2, MI_SIZE3, MI_SIZE4, MI_SIZE6, MI_SIZE8,
    MI_FPS = 150, MI_PAUSE_BG,
    MI_CHEATS = 165, MI_CHEATS_OFF, MI_WCORNER = 190, MI_WSIZE = 195, MI_WOP = 200, MI_WAUTO = 205, MI_HDTEXT = 206, MI_SLOT1 = 170, MI_SLOT2, MI_SLOT3, MI_SLOT4, MI_SLOT5, MI_BUG = 180, MI_UPDATE, MI_CONTROLS = 160, MI_ABOUT, MI_OPEN_SETTINGS, MI_WEBSITE, MI_DISCORD = 185, MI_LANG1 = 210, MI_LANG2, MI_LANG3, MI_LANG4, MI_LANG5, MI_UPD_AUTO = 216, MI_BACKUPS = 217, MI_MODS = 218, MI_MODEDIT = 219,
    MI_SNAP_SAVE = 220, MI_SNAP_LOAD, MI_SNAPS, MI_SNAP_UNDO, MI_SNAP_AUTO,
};

/* kinds in g_menu_items: a submenu runs from MK_SUB to its MK_END; MK_STOP ends the list */
enum { MK_STOP, MK_SUB, MK_END, MK_ITEM, MK_SEP };
enum { MF_PLANNED = 1 };                            /* not implemented yet: greyed out, kept so the menu shows where things will go */
typedef struct { unsigned char kind; int id; const char *label; const char *key; int flags; } MenuItem;
extern const MenuItem g_menu_items[];

void menu_init(SDL_Window *win);
void menu_show(int on);                             /* hidden in fullscreen */
void menu_check(int id, int on);
void menu_enable(int id, int on);
int menu_poll(void);                                /* the next chosen item id, or 0 */
void menu_open_path(const char *path);              /* opens a folder or file with the shell */
int menu_pick_file(SDL_Window *win, int save, const char *title, const char *def_name, char *out, size_t n);   /* native open/save dialog for .sav files: 1 = chosen */
int menu_http_get(const char *host, const char *path, char *out, size_t n);   /* HTTPS GET with short timeouts: 1 = got a 200 reply (body in out) */
void menu_message(SDL_Window *win, const char *title, const char *text);
void menu_os_version(char *out, size_t n);          /* name and build of the operating system (bug report) */
void menu_relaunch(void);                           /* start this program again (used by Reset) */
int menu_confirm(SDL_Window *win, const char *title, const char *text);   /* dark-free Yes/No box: 1 = yes */
