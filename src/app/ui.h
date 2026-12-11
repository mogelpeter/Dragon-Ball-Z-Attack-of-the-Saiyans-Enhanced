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
/* After ui_list, in the same frame: a picture at the right of the rows (0xAARRGGBB, up to 256 x 384; the snapshots' previews). */
void ui_list_image(const uint32_t *argb, int w, int h);
/* A question: buttons in a row, sel = the chosen one. Over a list or alone. */
void ui_dialog(const char *title, const char *text, const char *const *buttons, int n, int sel);
/* A table with two value columns (the controls: DS button | keyboard | gamepad). cells: n rows x 2 texts. sel_col: the chosen cell's column;
   wait: the chosen cell waits for a press (drawn in yellow); flash: a row that was just changed (-1 none). */
void ui_table(const char *title, const char *const heads[3], const char *const *labels, const char *const *subs, const char *const (*cells)[2], int n,
              int sel_row, int sel_col, int wait, int flash, int *top, const char *note, const char *foot);
/* A strip at the bottom of the window over the running game (no darkening): a gold title, body text (word-wrapped, \n breaks, up to 3 lines),
   a progress bar when pct >= 0 and an x button when closable. hot: 1 = the mouse is over the strip, 2 = over the x. */
void ui_banner(const char *title, const char *body, int pct, int closable, int hot);
int ui_banner_at(float x, float y);                     /* the last drawn strip: 0 not over it, 1 over the strip, 2 over its x */
void ui_present(void);
/* Mouse (window coordinates as in SDL events): the row or button under it in the last drawn panel, or -1. */
int ui_row_at(float x, float y);
int ui_button_at(float x, float y);
int ui_inside(float x, float y);
int ui_cell_at(float x, float y, int *row, int *col);   /* table: 1 = over a value cell (row, col 0 / 1); col -1 = over the row's name */                  /* over the panel at all */
