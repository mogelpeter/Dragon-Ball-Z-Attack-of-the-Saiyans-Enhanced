/* The window's own panels (ui.h): a dark blue panel with an orange frame, a yellow title and a highlighted row, drawn into a picture of the window's
   real size (sharp text at any window size) and shown over the game. The picture is only drawn again when something in it changed.
   GPL-3.0-or-later. */
#include "ui.h"
#include "machine.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* colours (0xRRGGBB): Dragon Ball Z: Goku's dark blue undershirt for the panel, his orange gi for the frame and the chosen row, the
   dragon balls' yellow for titles and marks */
#define C_BG     0x0C1A3Cu      /* the panel: dark Goku blue */
#define C_FRAME  0xF28A1Cu      /* the frame: gi orange */
#define C_SEL    0xD96A12u      /* the chosen row */
#define C_LINE   0x2A4A8Cu      /* separators, idle buttons' frames */
#define C_BTN    0x15295Au      /* idle buttons, the note box */
#define C_WHITE  0xFFFFFFu
#define C_TEXT   0xF2F5FFu
#define C_GREY   0x8EA0C8u      /* key help, greyed out rows */
#define C_DIM    0xC6D2EEu
#define C_GOLD   0xFFC83Au      /* dragon ball yellow */
#define C_WARN   0xFF5A44u      /* red (the stars on the balls) */
#define C_ON     0xFFC83Au      /* a code that is on: yellow tick and name */

static SDL_Renderer *g_ren; static SDL_Window *g_win;
static SDL_Texture *g_tex; static uint32_t *g_px; static int g_w, g_h;
static uint64_t g_hash, g_drawn_hash = 1;

/* what the frame shows: copied at the call, drawn in ui_present */
typedef struct { float px; int pw, ph, x0, y0, pad, row_h, head, foot, note_h, line, shown; } Geo;
#define MAXROWS 64
static struct { int on; char title[160], info[160], note[1200], foot[200]; UiRow rows[MAXROWS]; char lab[MAXROWS][200], rt[MAXROWS][64]; int n, sel_vis, scroll_up, scroll_dn; Geo geo;
                int img_on, img_w, img_h, img_box; uint32_t img[256 * 384]; } L;     /* img_box: width of the picture's column (output pixels) */
static struct { int on; char title[160], text[1600], btn[4][48]; int n, sel; } D;
#define TROWS 24
static struct { int on; char title[160], head[3][48], lab[TROWS][48], sub[TROWS][64], cell[TROWS][2][64], note[400], foot[200]; int n, first, sel_row, sel_col, wait, flash; Geo geo; } T;
static struct { int on; char title[160], body[600]; int pct, closable, hot; } B;
static int g_ban[4], g_banx[4];                                                /* the strip and its x (output pixels), 0 size = none */
static int g_cell[TROWS][2][4], g_tlab[TROWS][4], g_tn;
/* hit areas of the last drawn frame (output pixels) */
static int g_row_y[MAXROWS][2], g_row_first, g_panel[4], g_btn[4][4], g_nbtn;

void ui_init(SDL_Renderer *ren, SDL_Window *win) { g_ren = ren; g_win = win; }

static uint64_t mix(uint64_t h, const void *p, size_t n) { const unsigned char *b = p; for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 0x100000001B3ull; return h; }
static uint64_t mixs(uint64_t h, const char *s) { return mix(h, s ? s : "", s ? strlen(s) + 1 : 1); }
static void cpy(char *d, size_t n, const char *s) { snprintf(d, n, "%s", s ? s : ""); }

/* sizes from the window's height: readable on a small window and a big monitor alike */
static float base_px(void) { float px = g_h * 0.030f; if (px < 13) px = 13; if (px > 38) px = 38; return px; }
static void out_size(void) {
    int w = 0, h = 0; SDL_GetCurrentRenderOutputSize(g_ren, &w, &h);
    if (w < 64) w = 64; if (h < 64) h = 64;
    if (w != g_w || h != g_h || !g_px) {
        free(g_px); g_px = malloc((size_t)w * h * 4); g_w = w; g_h = h; g_drawn_hash = 1;
        if (g_tex) SDL_DestroyTexture(g_tex);
        g_tex = SDL_CreateTexture(g_ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
        if (g_tex) { SDL_SetTextureBlendMode(g_tex, SDL_BLENDMODE_BLEND); SDL_SetTextureScaleMode(g_tex, SDL_SCALEMODE_NEAREST); }
    }
}

/* ---- list geometry (shared by ui_list and the drawing) */
static int wrap_lines(const char *s, int max_w, float px, char out[][200], int max_lines);
static Geo list_geo(int n, const char *note) {
    Geo g; g.px = base_px(); g.line = g.px > 22 ? 3 : 2;
    g.row_h = (int)(g.px * 1.5f); g.pad = (int)(g.px * 1.0f); g.head = (int)(g.px * 2.2f); g.foot = (int)(g.px * 1.8f);
    g.pw = (int)(g.px * 32); if (g.pw > g_w - (int)g.px) g.pw = g_w - (int)g.px;
    char tmp[8][200]; int nl = note && *note ? wrap_lines(note, g.pw - 4 * g.pad, g.px * 0.82f, tmp, 5) : 0;
    g.note_h = nl ? nl * (int)(g.px * 0.82f * 1.3f) + g.pad : 0;
    int avail = g_h - (int)g.px - g.head - g.foot - g.note_h - g.pad;
    int max_rows = avail / g.row_h; if (max_rows < 3) max_rows = 3; if (max_rows > MAXROWS) max_rows = MAXROWS;
    g.shown = n < max_rows ? n : max_rows; if (g.shown < 1) g.shown = 1;
    g.ph = g.head + g.pad / 2 + g.shown * g.row_h + g.pad / 2 + g.note_h + g.foot;
    g.x0 = (g_w - g.pw) / 2; g.y0 = (g_h - g.ph) / 2; if (g.y0 < 0) g.y0 = 0;
    return g;
}

void ui_list(const char *title, const char *info, const UiRow *rows, int n, int sel, int *top, const char *note, const char *foot) {
    if (!g_ren) return;
    out_size();
    Geo g = list_geo(n, note);
    int t = top ? *top : 0;
    if (sel < t) t = sel; if (sel >= t + g.shown) t = sel - g.shown + 1;
    if (t > n - g.shown) t = n - g.shown; if (t < 0) t = 0;
    if (top) *top = t;
    L.on = 1; L.img_on = 0; L.img_box = 0; cpy(L.title, sizeof L.title, title); cpy(L.info, sizeof L.info, info); cpy(L.note, sizeof L.note, note); cpy(L.foot, sizeof L.foot, foot);
    L.n = 0; L.sel_vis = -1; g_row_first = t;
    for (int i = t; i < n && L.n < g.shown; i++, L.n++) {
        L.rows[L.n] = rows[i]; cpy(L.lab[L.n], sizeof L.lab[0], rows[i].label); cpy(L.rt[L.n], sizeof L.rt[0], rows[i].right);
        if (i == sel) L.sel_vis = L.n;
    }
    L.scroll_up = t > 0; L.scroll_dn = t + L.n < n; L.geo = g;
    uint64_t h = mix(g_hash ? g_hash : 0xCBF29CE484222325ull, "L", 1);
    h = mixs(h, L.title); h = mixs(h, L.info); h = mixs(h, L.note); h = mixs(h, L.foot);
    for (int i = 0; i < L.n; i++) { UiRow r = L.rows[i]; r.label = r.right = NULL; h = mix(h, &r, sizeof r); h = mixs(h, L.lab[i]); h = mixs(h, L.rt[i]); }
    int extra[4] = { L.n, L.sel_vis, L.scroll_up, L.scroll_dn }; g_hash = mix(h, extra, sizeof extra);
}
void ui_list_image(const uint32_t *argb, int w, int h) {
    if (!L.on || !argb || w <= 0 || h <= 0 || w > 256 || h > 384) return;
    L.img_on = 1; L.img_w = w; L.img_h = h; memcpy(L.img, argb, (size_t)w * h * 4);
    Geo *g = &L.geo; int rows_h = g->shown * g->row_h; if (rows_h < (int)(g->px * 6)) rows_h = (int)(g->px * 6);
    int box = rows_h * w / h; if (box > (int)(g->px * 12)) box = (int)(g->px * 12);
    int maxw = g_w - (int)g->px; if (maxw < g->pw) maxw = g->pw;             /* wider where the window has room, else the rows give up some of theirs */
    int npw = g->pw + box + g->pad; if (npw > maxw) npw = maxw;
    L.img_box = box + g->pad; if (L.img_box > npw * 2 / 5) L.img_box = npw * 2 / 5;
    g->pw = npw;
    g->x0 = (g_w - g->pw) / 2; if (g->x0 < 0) g->x0 = 0;
    g_hash = mix(g_hash, "I", 1); g_hash = mix(g_hash, &L.img_box, sizeof L.img_box); g_hash = mix(g_hash, argb, (size_t)w * h * 4);
}
void ui_dialog(const char *title, const char *text, const char *const *buttons, int n, int sel) {
    if (!g_ren) return;
    out_size();
    D.on = 1; cpy(D.title, sizeof D.title, title); cpy(D.text, sizeof D.text, text);
    if (n > 4) n = 4; if (n < 1) { n = 1; cpy(D.btn[0], sizeof D.btn[0], "OK"); } else for (int i = 0; i < n; i++) cpy(D.btn[i], sizeof D.btn[0], buttons[i]);
    D.n = n; D.sel = sel < 0 ? 0 : sel >= n ? n - 1 : sel;
    uint64_t h = mix(g_hash ? g_hash : 0xCBF29CE484222325ull, "D", 1); h = mixs(h, D.title); h = mixs(h, D.text);
    for (int i = 0; i < n; i++) h = mixs(h, D.btn[i]);
    int extra[2] = { D.n, D.sel }; g_hash = mix(h, extra, sizeof extra);
}

void ui_table(const char *title, const char *const heads[3], const char *const *labels, const char *const *subs, const char *const (*cells)[2], int n,
              int sel_row, int sel_col, int wait, int flash, int *top, const char *note, const char *foot) {
    if (!g_ren) return;
    out_size();
    if (n > TROWS) n = TROWS;
    Geo g = list_geo(n + 1, note); g.row_h = (int)(g.px * 1.75f);              /* taller rows: the cells are boxes */
    int avail = g_h - (int)g.px - g.head - g.foot - g.note_h - g.pad - g.row_h;   /* (one row for the column titles) */
    int max_rows = avail / g.row_h; if (max_rows < 3) max_rows = 3; g.shown = n < max_rows ? n : max_rows;
    g.ph = g.head + g.pad / 2 + (g.shown + 1) * g.row_h + g.pad / 2 + g.note_h + g.foot; g.y0 = (g_h - g.ph) / 2; if (g.y0 < 0) g.y0 = 0;
    int t = top ? *top : 0;
    if (sel_row < t) t = sel_row; if (sel_row >= t + g.shown) t = sel_row - g.shown + 1; if (t > n - g.shown) t = n - g.shown; if (t < 0) t = 0;
    if (top) *top = t;
    T.on = 1; T.geo = g; T.n = n; T.first = t; T.sel_row = sel_row; T.sel_col = sel_col; T.wait = wait; T.flash = flash;
    cpy(T.title, sizeof T.title, title); cpy(T.note, sizeof T.note, note); cpy(T.foot, sizeof T.foot, foot);
    for (int k = 0; k < 3; k++) cpy(T.head[k], sizeof T.head[0], heads ? heads[k] : "");
    uint64_t h = mix(g_hash ? g_hash : 0xCBF29CE484222325ull, "T", 1); h = mixs(h, T.title); h = mixs(h, T.note); h = mixs(h, T.foot);
    for (int k = 0; k < 3; k++) h = mixs(h, T.head[k]);
    for (int i = 0; i < n; i++) {
        cpy(T.lab[i], sizeof T.lab[0], labels[i]); cpy(T.sub[i], sizeof T.sub[0], subs ? subs[i] : NULL);
        cpy(T.cell[i][0], sizeof T.cell[0][0], cells[i][0]); cpy(T.cell[i][1], sizeof T.cell[0][0], cells[i][1]);
        h = mixs(h, T.lab[i]); h = mixs(h, T.sub[i]); h = mixs(h, T.cell[i][0]); h = mixs(h, T.cell[i][1]);
    }
    int extra[7] = { n, t, sel_row, sel_col, wait, flash, g.shown }; g_hash = mix(h, extra, sizeof extra);
}

void ui_banner(const char *title, const char *body, int pct, int closable, int hot) {
    if (!g_ren) return;
    out_size();
    B.on = 1; cpy(B.title, sizeof B.title, title); cpy(B.body, sizeof B.body, body); B.pct = pct > 100 ? 100 : pct; B.closable = closable; B.hot = hot;
    uint64_t h = mix(g_hash ? g_hash : 0xCBF29CE484222325ull, "B", 1); h = mixs(h, B.title); h = mixs(h, B.body);
    int extra[3] = { B.pct, B.closable, B.hot }; g_hash = mix(h, extra, sizeof extra);
}

/* ---- drawing */
static void fill(int x, int y, int w, int h, uint32_t rgb, int a) {
    uint32_t c = (uint32_t)a << 24 | (rgb & 0xFFFFFF);
    int x1 = x + w > g_w ? g_w : x + w, y1 = y + h > g_h ? g_h : y + h;
    for (int j = y < 0 ? 0 : y; j < y1; j++) for (int i = x < 0 ? 0 : x; i < x1; i++) g_px[j * g_w + i] = c;
}
static void frame(int x, int y, int w, int h, int t, uint32_t c) { fill(x, y, w, t, c, 255); fill(x, y + h - t, w, t, c, 255); fill(x, y, t, h, c, 255); fill(x + w - t, y, t, h, c, 255); }
static void tri_right(int x, int y, int s, uint32_t c) { for (int j = 0; j < s; j++) { int half = j < s / 2 ? j : s - 1 - j; fill(x, y + j, half + 1, 1, c, 255); } }
static void tri_down(int x, int y, int s, uint32_t c) { for (int i = 0; i < s; i++) { int half = i < s / 2 ? i : s - 1 - i; fill(x + i, y, 1, half + 1, c, 255); } }
static void tick(int x, int y, int s, uint32_t c) {
    int t = s / 7 + 1;
    for (int i = 0; i <= s / 3; i++) fill(x + i, y + s / 2 + i, t, t, c, 255);
    for (int i = 0; i <= s * 2 / 3; i++) fill(x + s / 3 + i, y + s / 2 + s / 3 - i, t, t, c, 255);
}
static void text(int x, int y, float px, uint32_t c, const char *s) { rt_ui_text(g_px, g_w, g_h, x, y, px, c, s); }
static void text_fit(int x, int y, int max_w, float px, uint32_t c, const char *s) {           /* cut with "..." when too long */
    if (rt_ui_text_width(px, s) <= max_w) { text(x, y, px, c, s); return; }
    char t[220]; size_t n = strlen(s); if (n > 200) n = 200;
    while (n > 0) { memcpy(t, s, n); strcpy(t + n, "..."); if (rt_ui_text_width(px, t) <= max_w) break; n--; while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--; }
    text(x, y, px, c, t);
}
static int wrap_lines(const char *s, int max_w, float px, char out[][200], int max_lines) {    /* whole words per line; \n breaks */
    int n = 0;
    while (s && *s && n < max_lines) {
        while (*s == ' ') s++;
        if (*s == '\n') { s++; out[n++][0] = 0; continue; }
        size_t best = 0, i = 0;
        for (;;) {
            size_t j = i; while (s[j] && s[j] != ' ' && s[j] != '\n') j++;
            if (j > 198) j = 198;
            char b[200]; memcpy(b, s, j); b[j] = 0;
            if (best && rt_ui_text_width(px, b) > max_w) break;
            best = j;
            if (!s[j] || s[j] == '\n' || j >= 198) break;
            i = j + 1;
        }
        memcpy(out[n], s, best); out[n][best] = 0; n++;
        s += best; if (*s == '\n') s++;
    }
    return n;
}
static void panel(int x0, int y0, int pw, int ph, int line) {
    fill(x0, y0, pw, ph, C_BG, 255);
    frame(x0 + line, y0 + line, pw - 2 * line, ph - 2 * line, line, C_FRAME);
}

static void draw_list(void) {
    Geo g = L.geo;
    float px = g.px; int x0 = g.x0, y0 = g.y0, pw = g.pw, ph = g.ph, pad = g.pad, line = g.line;
    g_panel[0] = x0; g_panel[1] = y0; g_panel[2] = pw; g_panel[3] = ph;
    panel(x0, y0, pw, ph, line);
    /* title, and at its right the info ("3 on") */
    int iw = L.info[0] ? rt_ui_text_width(px * 0.8f, L.info) : 0;
    text_fit(x0 + pad, y0 + (g.head - (int)(px * 1.1f)) / 2, pw - 2 * pad - iw - pad, px * 1.1f, C_GOLD, L.title);
    if (iw) text(x0 + pw - pad - iw, y0 + (g.head - (int)(px * 0.8f)) / 2 + (int)(px * 0.1f), px * 0.8f, C_DIM, L.info);
    fill(x0 + pad, y0 + g.head - line, pw - 2 * pad, line, C_LINE, 255);
    int ry = y0 + g.head + pad / 2;
    for (int i = 0; i < MAXROWS; i++) g_row_y[i][0] = g_row_y[i][1] = 0;
    for (int i = 0; i < L.n; i++, ry += g.row_h) {
        const UiRow *r = &L.rows[i]; int sel = i == L.sel_vis;
        g_row_y[i][0] = ry; g_row_y[i][1] = ry + g.row_h;
        if (sel) fill(x0 + line * 3, ry, pw - line * 6 - L.img_box, g.row_h, C_SEL, 255);
        int ty = ry + (g.row_h - (int)px) / 2, cx = x0 + pad + r->indent * (int)(px * 1.2f);
        if (sel) tri_right(cx - (int)(px * 0.75f), ty + (int)(px * 0.22f), (int)(px * 0.6f), C_WHITE);
        if (r->folder) { int s = (int)(px * 0.55f); if (r->folder == 2) tri_down(cx + (int)(px * 0.1f), ty + (int)(px * 0.35f), s, C_GOLD); else tri_right(cx + (int)(px * 0.2f), ty + (int)(px * 0.2f), s, C_GOLD); }
        else if (r->check >= 0) {
            int s = (int)(px * 0.8f), bx = cx, by = ty + (int)(px * 0.12f);
            frame(bx, by, s, s, px > 22 ? 2 : 1, sel ? C_WHITE : r->disabled ? C_GREY : C_DIM);
            if (r->check) tick(bx + s / 8, by - s / 8, s, sel ? C_WHITE : C_ON);
        }
        int lx = cx + (int)(px * 1.3f), right = x0 + pw - pad - L.img_box;
        if (L.rt[i][0]) { float rp = px * 0.8f; int rw = rt_ui_text_width(rp, L.rt[i]); text(right - rw, ty + (int)(px * 0.12f), rp, sel ? C_WHITE : r->warn ? C_WARN : C_GREY, L.rt[i]); right -= rw + (int)(px * 0.8f); }
        uint32_t c = sel && !r->disabled ? C_WHITE : r->disabled ? C_GREY : r->gold ? C_GOLD : r->warn ? C_WARN : r->check == 1 ? C_ON : r->folder ? C_DIM : C_TEXT;
        text_fit(lx, ty, right - lx, px, c, L.lab[i]);
    }
    if (L.img_on && L.img_box > g.pad) {                                       /* the picture, scaled to its column (nearest) */
        int bw = L.img_box - g.pad, bh = g.shown * g.row_h; if (bh < (int)(px * 6)) bh = (int)(px * 6);
        int dw = bw, dh = dw * L.img_h / L.img_w; if (dh > bh) { dh = bh; dw = dh * L.img_w / L.img_h; }
        int ix = x0 + pw - pad - dw, iy = y0 + g.head + pad / 2;
        frame(ix - line, iy - line, dw + 2 * line, dh + 2 * line, line, C_LINE);
        for (int y = 0; y < dh; y++) { if (iy + y < 0 || iy + y >= g_h) continue; const uint32_t *src = L.img + (size_t)(y * L.img_h / dh) * L.img_w;
            for (int x = 0; x < dw; x++) if (ix + x >= 0 && ix + x < g_w) g_px[(size_t)(iy + y) * g_w + ix + x] = 0xFF000000u | src[x * L.img_w / dw]; }
    }
    if (L.scroll_up) fill(x0 + pw / 2 - (int)px, y0 + g.head + 1, 2 * (int)px, line, C_GOLD, 255);
    if (L.scroll_dn) fill(x0 + pw / 2 - (int)px, ry + pad / 2 - line, 2 * (int)px, line, C_GOLD, 255);
    /* the note box */
    int ny = ry + pad / 2;
    if (g.note_h) {
        float np = px * 0.82f; char ln[8][200]; int nl = wrap_lines(L.note, pw - 4 * pad, np, ln, 5);
        fill(x0 + pad, ny, pw - 2 * pad, g.note_h - pad / 2, C_BTN, 255);
        for (int k = 0; k < nl; k++) text(x0 + 2 * pad, ny + pad / 4 + k * (int)(np * 1.3f), np, C_DIM, ln[k]);
        ny += g.note_h;
    }
    /* the key help */
    fill(x0 + pad, y0 + ph - g.foot, pw - 2 * pad, line, C_LINE, 255);
    text_fit(x0 + pad, y0 + ph - g.foot + (g.foot - (int)(px * 0.8f)) / 2, pw - 2 * pad, px * 0.8f, C_GREY, L.foot);
}

static void draw_table(void) {
    Geo g = T.geo; float px = g.px; int x0 = g.x0, y0 = g.y0, pw = g.pw, ph = g.ph, pad = g.pad, line = g.line, rh = g.row_h;
    g_panel[0] = x0; g_panel[1] = y0; g_panel[2] = pw; g_panel[3] = ph;
    panel(x0, y0, pw, ph, line);
    text_fit(x0 + pad, y0 + (g.head - (int)(px * 1.1f)) / 2, pw - 2 * pad, px * 1.1f, C_GOLD, T.title);
    fill(x0 + pad, y0 + g.head - line, pw - 2 * pad, line, C_LINE, 255);
    /* columns: the name, then two equal cells */
    int inner = pw - 2 * pad, labw = inner * 30 / 100, gap = (int)(px * 0.6f), cw = (inner - labw - 2 * gap) / 2;
    int cx[2] = { x0 + pad + labw + gap, x0 + pad + labw + 2 * gap + cw };
    int y = y0 + g.head + pad / 2;
    float hp = px * 0.85f;
    text(x0 + pad + (int)(px * 0.4f), y + (rh - (int)hp) / 2, hp, C_GOLD, T.head[0]);
    for (int k = 0; k < 2; k++) { int w = rt_ui_text_width(hp, T.head[k + 1]); text(cx[k] + (cw - w) / 2, y + (rh - (int)hp) / 2, hp, C_GOLD, T.head[k + 1]); }
    y += rh;
    g_tn = 0;
    for (int r = T.first; r < T.n && r < T.first + g.shown; r++, y += rh) {
        int sel = r == T.sel_row, idx = g_tn++;
        if (sel) fill(x0 + line * 3, y, pw - line * 6, rh, 0x1B3570u, 255);               /* the chosen row: a lighter blue band */
        else if ((r & 1) == 0) fill(x0 + line * 3, y, pw - line * 6, rh, 0x10224Au, 255);  /* every other row shaded: easier to follow a line */
        if (r == T.flash) fill(x0 + line * 3, y, line * 2, rh, C_GOLD, 255);
        int ty = y + (rh - (int)px) / 2;
        if (sel) tri_right(x0 + pad - (int)(px * 0.55f), ty + (int)(px * 0.2f), (int)(px * 0.6f), C_WHITE);
        int lw = rt_ui_text_width(px, T.lab[r]);
        text(x0 + pad + (int)(px * 0.4f), ty, px, sel ? C_WHITE : C_TEXT, T.lab[r]);
        if (T.sub[r][0]) text_fit(x0 + pad + (int)(px * 0.4f) + lw + (int)(px * 0.5f), ty + (int)(px * 0.22f), labw - lw - (int)(px * 1.0f), px * 0.72f, C_GREY, T.sub[r]);
        g_tlab[idx][0] = x0; g_tlab[idx][1] = y; g_tlab[idx][2] = labw + pad; g_tlab[idx][3] = rh;
        for (int k = 0; k < 2; k++) {
            int bx = cx[k], by = y + rh / 8, bw = cw, bh = rh - rh / 4;
            int on = sel && T.sel_col == k, waiting = on && T.wait;
            uint32_t bg = waiting ? C_GOLD : on ? C_SEL : C_BTN, fr = waiting ? C_WHITE : on ? C_WHITE : C_LINE, tc = waiting ? 0x10224Au : on ? C_WHITE : C_DIM;
            fill(bx, by, bw, bh, bg, 255); frame(bx, by, bw, bh, px > 22 ? 2 : 1, fr);
            const char *t = waiting ? (k == 0 ? "press a key..." : "press a button...") : T.cell[r][k];
            float cp = px * 0.92f; int tw = rt_ui_text_width(cp, t);
            if (tw > bw - (int)px) text_fit(bx + (int)(px * 0.4f), by + (bh - (int)cp) / 2, bw - (int)(px * 0.8f), cp, tc, t);
            else text(bx + (bw - tw) / 2, by + (bh - (int)cp) / 2, cp, tc, t);
            g_cell[idx][k][0] = bx; g_cell[idx][k][1] = by; g_cell[idx][k][2] = bw; g_cell[idx][k][3] = bh;
        }
    }
    if (T.first > 0) fill(x0 + pw / 2 - (int)px, y0 + g.head + rh, 2 * (int)px, line, C_GOLD, 255);
    if (T.first + g.shown < T.n) fill(x0 + pw / 2 - (int)px, y - line, 2 * (int)px, line, C_GOLD, 255);
    int ny = y + pad / 2;
    if (g.note_h) {
        float np = px * 0.82f; char ln[8][200]; int nl = wrap_lines(T.note, pw - 4 * pad, np, ln, 5);
        fill(x0 + pad, ny, pw - 2 * pad, g.note_h - pad / 2, C_BTN, 255);
        for (int k = 0; k < nl; k++) text(x0 + 2 * pad, ny + pad / 4 + k * (int)(np * 1.3f), np, C_TEXT, ln[k]);
    }
    fill(x0 + pad, y0 + ph - g.foot, pw - 2 * pad, line, C_LINE, 255);
    text_fit(x0 + pad, y0 + ph - g.foot + (g.foot - (int)(px * 0.8f)) / 2, pw - 2 * pad, px * 0.8f, C_GREY, T.foot);
}

static void draw_dialog(void) {
    float px = base_px(); int line = px > 22 ? 3 : 2, pad = (int)(px * 1.1f), head = (int)(px * 2.2f);
    int pw = (int)(px * 26); if (pw > g_w - (int)px) pw = g_w - (int)px;
    char ln[24][200]; int nl = wrap_lines(D.text, pw - 2 * pad, px * 0.9f, ln, 24);
    int lh = (int)(px * 0.9f * 1.35f), bh = (int)(px * 1.9f);
    int ph = head + pad + nl * lh + pad + bh + pad;
    int x0 = (g_w - pw) / 2, y0 = (g_h - ph) / 2; if (y0 < 0) y0 = 0;
    for (int i = 0; i < g_w * g_h; i++) {                                     /* what is behind (the list, the game), dimmed */
        uint32_t c = g_px[i], a = c >> 24; if (a < 140) a = 140;
        g_px[i] = a << 24 | (((c >> 16) & 255) * 9 / 20) << 16 | (((c >> 8) & 255) * 9 / 20) << 8 | ((c & 255) * 9 / 20);
    }
    panel(x0, y0, pw, ph, line);
    g_panel[0] = x0; g_panel[1] = y0; g_panel[2] = pw; g_panel[3] = ph;
    text_fit(x0 + pad, y0 + (head - (int)(px * 1.1f)) / 2, pw - 2 * pad, px * 1.1f, C_GOLD, D.title);
    fill(x0 + pad, y0 + head - line, pw - 2 * pad, line, C_LINE, 255);
    int y = y0 + head + pad;
    for (int k = 0; k < nl; k++, y += lh) text(x0 + pad, y, px * 0.9f, C_TEXT, ln[k]);
    y += pad;
    int gap = (int)(px * 0.8f), tw = 0, bw[4];
    for (int i = 0; i < D.n; i++) { bw[i] = rt_ui_text_width(px, D.btn[i]) + 2 * pad; if (bw[i] < (int)(px * 5)) bw[i] = (int)(px * 5); tw += bw[i] + (i ? gap : 0); }
    int bx = x0 + pw - pad - tw; if (bx < x0 + pad) bx = x0 + pad;
    g_nbtn = D.n;
    for (int i = 0; i < D.n; i++) {
        int on = i == D.sel;
        fill(bx, y, bw[i], bh, on ? C_SEL : C_BTN, 255); frame(bx, y, bw[i], bh, px > 22 ? 2 : 1, on ? C_WHITE : C_LINE);
        int lw = rt_ui_text_width(px, D.btn[i]); text(bx + (bw[i] - lw) / 2, y + (bh - (int)px) / 2, px, on ? C_WHITE : C_DIM, D.btn[i]);
        g_btn[i][0] = bx; g_btn[i][1] = y; g_btn[i][2] = bw[i]; g_btn[i][3] = bh;
        bx += bw[i] + gap;
    }
}

static void draw_banner(void) {                                               /* bottom strip: the game stays visible above it */
    float px = base_px() * 0.9f; int line = px > 22 ? 3 : 2, pad = (int)(px * 0.8f);
    int pw = (int)(px * 34); if (pw > g_w - (int)(px * 0.6f)) pw = g_w - (int)(px * 0.6f);
    int xs = B.closable ? (int)(px * 1.5f) : 0;
    float bp = px * 0.85f; char ln[3][200]; int nl = wrap_lines(B.body, pw - 2 * pad - xs, bp, ln, 3);
    int th = (int)(px * 1.5f), lh = (int)(bp * 1.3f), barh = B.pct >= 0 ? (int)(px * 0.7f) + pad / 2 : 0;
    int ph = pad / 2 + th + nl * lh + barh + pad / 2 + line;
    int x0 = (g_w - pw) / 2, y0 = g_h - ph - (int)(px * 0.3f);
    fill(x0, y0, pw, ph, B.hot == 1 ? 0x15295Au : C_BG, 240);
    frame(x0, y0, pw, ph, line, C_FRAME);
    g_ban[0] = x0; g_ban[1] = y0; g_ban[2] = pw; g_ban[3] = ph;
    text_fit(x0 + pad, y0 + pad / 2 + (th - (int)(px * 1.05f)) / 2, pw - 2 * pad - xs, px * 1.05f, C_GOLD, B.title);
    int y = y0 + pad / 2 + th;
    for (int k = 0; k < nl; k++, y += lh) text(x0 + pad, y, bp, k ? C_DIM : C_TEXT, ln[k]);
    if (B.pct >= 0) {                                                              /* the progress bar */
        int bx = x0 + pad, bw = pw - 2 * pad, bh = (int)(px * 0.7f), by = y + pad / 4;
        fill(bx, by, bw, bh, C_BTN, 255); fill(bx, by, bw * (B.pct < 0 ? 0 : B.pct) / 100, bh, C_FRAME, 255); frame(bx, by, bw, bh, 1, C_LINE);
    }
    g_banx[2] = g_banx[3] = 0;
    if (B.closable) {                                                              /* the x: hides the strip */
        int s = (int)(px * 1.2f), bx = x0 + pw - line - (int)(px * 0.3f) - s, by = y0 + line + (int)(px * 0.3f);
        fill(bx, by, s, s, B.hot == 2 ? C_SEL : C_BTN, 255); frame(bx, by, s, s, 1, B.hot == 2 ? C_WHITE : C_LINE);
        int w = rt_ui_text_width(px, "x"); text(bx + (s - w) / 2, by + (s - (int)px) / 2 - (int)(px * 0.1f), px, C_WHITE, "x");
        g_banx[0] = bx; g_banx[1] = by; g_banx[2] = s; g_banx[3] = s;
    }
}

void ui_present(void) {
    if (!B.on) g_ban[2] = g_ban[3] = g_banx[2] = g_banx[3] = 0;
    if (!g_ren || (!L.on && !D.on && !T.on && !B.on)) { L.on = D.on = T.on = B.on = 0; g_hash = 0; return; }
    out_size();
    if (!g_px || !g_tex) { L.on = D.on = T.on = B.on = 0; g_hash = 0; return; }
    if (g_hash != g_drawn_hash) {
        uint32_t back = L.on || D.on || T.on ? 0x8C000000u : 0;                  /* the game, darkened behind a panel; a strip alone leaves it clear */
        for (int i = 0; i < g_w * g_h; i++) g_px[i] = back;
        g_nbtn = 0; g_tn = 0; for (int i = 0; i < MAXROWS; i++) g_row_y[i][0] = g_row_y[i][1] = 0;
        if (B.on) draw_banner();
        if (L.on) draw_list();
        if (T.on) draw_table();
        if (D.on) draw_dialog();
        SDL_UpdateTexture(g_tex, NULL, g_px, g_w * 4);
        g_drawn_hash = g_hash;
    }
    int lw, lh; SDL_RendererLogicalPresentation mode; SDL_GetRenderLogicalPresentation(g_ren, &lw, &lh, &mode);
    SDL_SetRenderLogicalPresentation(g_ren, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
    SDL_RenderTexture(g_ren, g_tex, NULL, NULL);
    SDL_SetRenderLogicalPresentation(g_ren, lw, lh, mode);
    L.on = D.on = T.on = B.on = 0; g_hash = 0;
}

/* mouse: SDL window coordinates -> output pixels */
static void to_px(float *x, float *y) { float d = g_win ? SDL_GetWindowPixelDensity(g_win) : 1; if (d <= 0) d = 1; *x *= d; *y *= d; }
int ui_inside(float x, float y) { to_px(&x, &y); return x >= g_panel[0] && x < g_panel[0] + g_panel[2] && y >= g_panel[1] && y < g_panel[1] + g_panel[3]; }
int ui_row_at(float x, float y) {
    to_px(&x, &y);
    if (x < g_panel[0] || x >= g_panel[0] + g_panel[2]) return -1;
    for (int i = 0; i < MAXROWS; i++) if (g_row_y[i][1] > g_row_y[i][0] && y >= g_row_y[i][0] && y < g_row_y[i][1]) return g_row_first + i;
    return -1;
}
int ui_banner_at(float x, float y) {
    to_px(&x, &y);
    if (g_banx[2] && x >= g_banx[0] && x < g_banx[0] + g_banx[2] && y >= g_banx[1] && y < g_banx[1] + g_banx[3]) return 2;
    return g_ban[2] && x >= g_ban[0] && x < g_ban[0] + g_ban[2] && y >= g_ban[1] && y < g_ban[1] + g_ban[3];
}
int ui_button_at(float x, float y) {
    to_px(&x, &y);
    for (int i = 0; i < g_nbtn; i++) if (x >= g_btn[i][0] && x < g_btn[i][0] + g_btn[i][2] && y >= g_btn[i][1] && y < g_btn[i][1] + g_btn[i][3]) return i;
    return -1;
}
int ui_cell_at(float x, float y, int *row, int *col) {
    to_px(&x, &y);
    for (int i = 0; i < g_tn; i++) {
        for (int k = 0; k < 2; k++) { const int *c = g_cell[i][k]; if (x >= c[0] && x < c[0] + c[2] && y >= c[1] && y < c[1] + c[3]) { *row = T.first + i; *col = k; return 1; } }
        const int *l = g_tlab[i]; if (x >= l[0] && x < l[0] + l[2] && y >= l[1] && y < l[1] + l[3]) { *row = T.first + i; *col = -1; return 1; }
    }
    return 0;
}
