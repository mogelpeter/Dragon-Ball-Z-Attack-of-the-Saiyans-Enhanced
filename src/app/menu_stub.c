/* Menu functions for platforms without the native Windows menu bar (Linux, Steam Deck): no menu bar, everything is on keys (F1 controls, F2 layout, F4 cheats, F10 bug report ...)
   and the dialogs are SDL message boxes. Export / import of the save use fixed file names in the game folder. GPL-3.0-or-later. */
#include "menu.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/utsname.h>

void menu_init(SDL_Window *win) { (void)win; }
void menu_show(int on) { (void)on; }
void menu_check(int id, int on) { (void)id; (void)on; }
void menu_enable(int id, int on) { (void)id; (void)on; }
int menu_poll(void) { return 0; }

void menu_open_path(const char *path) {
    char url[2100]; if (!strncmp(path, "http", 4)) snprintf(url, sizeof url, "%s", path); else snprintf(url, sizeof url, "file://%s", path);
    SDL_OpenURL(url);
}
void menu_message(SDL_Window *win, const char *title, const char *text) { SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, title, text, win); }
int menu_confirm(SDL_Window *win, const char *title, const char *text) {
    SDL_MessageBoxButtonData b[2] = { { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Yes" }, { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "No" } };
    SDL_MessageBoxData d = { SDL_MESSAGEBOX_INFORMATION, win, title, text, 2, b, NULL }; int hit = 0;
    return SDL_ShowMessageBox(&d, &hit) && hit == 1;
}
/* No native file dialog: export writes <game folder>/<default name>, import reads <game folder>/import.sav (or import.dsv). */
int menu_pick_file(SDL_Window *win, int save, const char *title, const char *def_name, char *out, size_t n) {
    const char *base = SDL_GetBasePath(); char p[900];
    if (save) { snprintf(out, n, "%s%s", base ? base : "./", def_name ? def_name : "dbz-save.sav"); return 1; }
    const char *names[2] = { "import.sav", "import.dsv" };
    for (int i = 0; i < 2; i++) { snprintf(p, sizeof p, "%s%s", base ? base : "./", names[i]); SDL_PathInfo pi; if (SDL_GetPathInfo(p, &pi)) { snprintf(out, n, "%s", p); return 1; } }
    menu_message(win, title, "Put the save file next to the game and name it import.sav (or import.dsv), then try again.");
    return 0;
}
void menu_os_version(char *out, size_t n) { struct utsname u; if (uname(&u) == 0) snprintf(out, n, "%.40s %.60s", u.sysname, u.release); else snprintf(out, n, "%s", SDL_GetPlatform()); }
void menu_relaunch(void) {
    char buf[4096]; FILE *f = fopen("/proc/self/cmdline", "rb"); if (!f) return;
    size_t len = fread(buf, 1, sizeof buf - 1, f); fclose(f); buf[len] = 0;
    const char *args[64]; int n = 0; for (size_t i = 0; i < len && n < 63; i += strlen(buf + i) + 1) args[n++] = buf + i; args[n] = NULL;
    SDL_Process *p = SDL_CreateProcess(args, false); if (p) SDL_DestroyProcess(p);
}
int menu_http_get(const char *host, const char *path, char *out, size_t n) {          /* curl is on every Linux; -f fails on HTTP errors */
    char cmd[600]; out[0] = 0; snprintf(cmd, sizeof cmd, "curl -sf -m 6 -H 'Accept: application/vnd.github+json' 'https://%s%s' 2>/dev/null", host, path);
    FILE *p = popen(cmd, "r"); if (!p) return 0; size_t used = fread(out, 1, n - 1, p); out[used] = 0; return pclose(p) == 0 && used > 0;
}
