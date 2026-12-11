/* The window's own panels, drawn over the game (no pop-up windows): lists (cheats, controls, save backups) and questions, in a Dragon Ball Z
   coloured panel (dark blue, orange frame, yellow title), for keyboard, gamepad and mouse. Text in the system font at the window's real resolution.
   GPL-3.0-or-later. */
#pragma once
#include <SDL3/SDL.h>

typedef struct {
    const char *label;
    const char *right;          /* text at the right edge (a key, a state), or NULL */
    int indent;                 /* 0 top level, 1 inside a folder */
    int check;                  /* -1 no box, 0 off, 1 on */
    int folder;                 /* 0 no, 1 closed, 2 open */
    int disabled;               /* greyed out, cannot be chosen */
    int warn;                   /* shown with a warning mark (orange) */
    int gold;                   /* label in gold (e.g. "Back to the game") */
} UiRow;

void ui_init(SDL_Renderer *ren, SDL_Window *win);
/* One panel per frame, then ui_present(). top: the first row shown (kept so the chosen row is visible). note: text under the rows (word-wrapped). */
void ui_list(const char *title, const char *info, const UiRow *rows, int n, int sel, int *top, const char *note, const char *foot);
/* A question: buttons in a row, sel = the chosen one. Over a list or alone. */
void ui_dialog(const char *title, const char *text, const char *const *buttons, int n, int sel);
void ui_present(void);
/* Mouse (window coordinates as in SDL events): the row or button under it in the last drawn panel, or -1. */
int ui_row_at(float x, float y);
int ui_button_at(float x, float y);
int ui_inside(float x, float y);                  /* over the panel at all */
