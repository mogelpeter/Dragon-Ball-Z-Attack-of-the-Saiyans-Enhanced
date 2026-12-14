/* HD text (Enhanced mode, see docs/HD-TEXT.md): follows the glyphs the game draws into its tile canvases and draws them again at hi-res from a TrueType font.
   The game has one routine that plots a letter into a 4 bit canvas in RAM (hooked at its entry by armlift: rt_glyph_hook); every pixel that routine changes is tagged with the
   glyph instance; the 2D renderer leaves tagged pixels out of the hi-res picture and rt_text_draw puts the letters back at S times the size. GPL-3.0-or-later. */
#include "machine.h"
#include "snapshot.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "../third_party/stb_truetype.h"

#define CANVAS_BYTES 0x6000                    /* 32 tile columns x 24 tiles x 32 bytes: a 256 x 192 canvas of 4 bit pixels, column-major */
#define CANVAS_NIB (CANVAS_BYTES * 2)
#define MAXC 8
#define NINST 8192
#define PEND_W 128                                 /* the widest cell (a label picture) */

unsigned long long rt_frame_no;                 /* set by the test harness (debug logs only) */
int rt_hd_text;                                 /* set by the front end (settings hd_text) */
typedef struct { uint32_t id; uint16_t ch; int16_t x, y; uint8_t w, h; uint8_t canvas; uint8_t mono; uint16_t npix; } Inst;   /* mono: bit 0 = a label picture (blit), fitted to its own pixels; bits 4-7 = an outline / shadow pass: where its letter is (pass_dir) */
static uint32_t cbase[MAXC]; static int ncanvas;
static uint32_t tag[MAXC][CANVAS_NIB];           /* (instance id << 4) | pixel value, 0 = none */
static uint8_t bef[MAXC][CANVAS_NIB];            /* the canvas pixel before the letter (its background; for the passes of one letter: before the first pass) */
static Inst inst[NINST]; static uint32_t next_id = 1;
static struct { int active, canvas, x0, y0, w, h; uint32_t id; uint8_t before[PEND_W * 32]; } pend;
static struct { uint32_t src, dst, len; } dma[24]; static int ndma;
#define NATLAS 512
static struct { uint32_t addr; uint16_t ch; uint8_t w, h; } atlas[NATLAS]; static int natlas; static unsigned atlas_rr;   /* letters drawn into a cache: cell address -> letter */

/* The game draws outlined / shadowed text by drawing the same letter several times 1 px apart (see rt_text_draw), always one right after the other. So the passes are
   recognised while they are drawn: a letter drawn directly after the same letter 1 px away takes that one as its pass. (Not by the instance ids: those are reused when a
   text is drawn again, so old and new ones mix and a letter could count as a pass of one that is long gone.) */
#define MONO_LABEL 1
static uint32_t run_id[8]; static int nrun;         /* the same letter drawn without another one in between */
static inline int pass_dir(const Inst *q) { return q->mono >> 4; }                  /* 0 = a letter of its own, else (dy + 1) * 3 + (dx + 1) + 1 of its letter */
static int same_letter(const Inst *a, const Inst *b) { return a->id != b->id && a->canvas == b->canvas && a->ch == b->ch && a->h == b->h && abs(a->x - b->x) <= 1 && abs(a->y - b->y) <= 1 && (a->x != b->x || a->y != b->y); }
static void link_pass(Inst *q, const Inst *in) { q->mono = (uint8_t)((q->mono & 15) | ((in->y - q->y + 1) * 3 + (in->x - q->x + 1) + 1) << 4); }
static int is_pass_of(const Inst *q, const Inst *in) { int d = pass_dir(q) - 1; return d >= 0 && d < 9 && q->id != in->id && q->canvas == in->canvas && q->ch == in->ch && q->h == in->h && q->x + d % 3 - 1 == in->x && q->y + d / 3 - 1 == in->y; }
static void note_letter(uint32_t id) {
    Inst *in = &inst[id % NINST]; in->mono &= 15;
    const Inst *l = nrun ? &inst[run_id[nrun - 1] % NINST] : NULL;
    if (l && (l->id != run_id[nrun - 1] || l->ch != in->ch || l->canvas != in->canvas || abs(l->x - in->x) > 2 || abs(l->y - in->y) > 2)) nrun = 0;
    for (int i = 0; i < nrun; i++) { Inst *q = &inst[run_id[i] % NINST]; if (q->id == run_id[i] && same_letter(q, in)) link_pass(q, in); }
    if (nrun == 8) { memmove(run_id, run_id + 1, sizeof run_id - sizeof run_id[0]); nrun--; }
    run_id[nrun++] = id;
}

static int canvas_index(uint32_t base) {
    for (int i = 0; i < ncanvas; i++) if (cbase[i] == base) return i;
    if (ncanvas == MAXC) return -1;
    cbase[ncanvas] = base; return ncanvas++;
}
static inline uint32_t nib_index(int x, int y) { return ((uint32_t)(x >> 3) * 768 + (uint32_t)y * 4 + (uint32_t)((x & 7) >> 1)) * 2 + (uint32_t)(x & 1); }
static inline int canvas_nib(int c, uint32_t ni) { uint8_t b = ram[((cbase[c] & 0x3FFFFF) + (ni >> 1)) & 0x3FFFFF]; return (ni & 1) ? b >> 4 : b & 15; }

/* the instance that already shows this letter at this place (drawn again every frame, e.g. the battle panel's numbers): it is reused, so redraws use up no
   instance ids (else letters drawn only once, like the name above them, fell out of the table after a few seconds and showed as DS pixels again) */
static uint32_t same_shown(int ci, int x0, int y0, int w, int h, int ch) {
    for (int yy = 0; yy < h; yy++) for (int xx = 0; xx < w; xx++) {
        int x = x0 + xx, y = y0 + yy; if (x < 0 || y < 0 || x >= 256 || y >= 192) continue;
        uint32_t t = tag[ci][nib_index(x, y)] >> 4; if (!t) continue;
        const Inst *q = &inst[t % NINST];
        if (q->id == t && q->canvas == ci && q->ch == ch && q->x == x0 && q->y == y0 && q->w == w && q->h == h && next_id - t < NINST) return t;
    }
    for (uint32_t t = next_id - 1; t >= 1 && next_id - t <= 1024; t--) {   /* (an outline pass the later passes cover completely owns no pixel any more) */
        const Inst *q = &inst[t % NINST];
        if (q->id == t && q->canvas == ci && q->ch == ch && q->x == x0 && q->y == y0 && q->w == w && q->h == h) return t;
    }
    return 0;
}
static void flush_pending(void) {
    if (!pend.active) return; pend.active = 0;
    int own = 0;
    for (int yy = 0; yy < pend.h; yy++) for (int xx = 0; xx < pend.w; xx++) {
        int x = pend.x0 + xx, y = pend.y0 + yy; if (x < 0 || y < 0 || x >= 256 || y >= 192) continue;
        uint32_t ni = nib_index(x, y); int now = canvas_nib(pend.canvas, ni);
        if (now && now != pend.before[yy * PEND_W + xx]) {
            uint32_t old = tag[pend.canvas][ni];             /* drawn over a letter that still shows (an outline pass, a neighbour's outline): the background is that one's */
            if (!pend.id) { tag[pend.canvas][ni] = 0; continue; }   /* an icon, not a letter */
            if (!(old >> 4 && pend.before[yy * PEND_W + xx] == (int)(old & 15))) bef[pend.canvas][ni] = pend.before[yy * PEND_W + xx];
            tag[pend.canvas][ni] = pend.id << 4 | (uint32_t)now; }
        if ((tag[pend.canvas][ni] >> 4) == pend.id) own++;
    }
    if (pend.id) inst[pend.id % NINST].npix = (uint16_t)own;          /* the pixels it owns now (a reused instance redrawn after the cell was cleared counts them again, not twice) */
}

/* the message parser waits `frames` after each letter (normally one game tick, so one letter per two frames, and the parser only goes on to the next letter once the wait is
   over). cheat_shift[2]: 1 = faster: two of every three letters get no wait, so three letters per tick; 2 = instant: no wait at all (until the next pause in the text). */
uint32_t rt_msg_delay(uint32_t frames) {
    static unsigned n;
    if (cheat_shift[2] == 1) return (++n % 3) ? 0 : frames;
    return cheat_shift[2] >= 2 ? 0 : frames;
}
void rt_glyph_done(Cpu *c) { (void)c; if (rt_hd_text) flush_pending(); }          /* the glyph routine finished: what it changed in its cell is exactly the letter */
void rt_glyph_hook(Cpu *c) {
    static int log = -1, n, from; if (log < 0) { log = getenv("DBZ_GLYPHLOG") != NULL; from = log ? atoi(getenv("DBZ_GLYPHLOG")) : 0; }
    uint32_t d = c->r[1], arg = a9_rd32(c->r[13]);
    if (log && gx_frames >= from && n++ < 100000) fprintf(stderr, "[glyph] f %d rf %llu x %u y %u char %u canvas %08X w %d h %d\n", gx_frames, rt_frame_no, c->r[2], c->r[3], arg, a9_rd32(d), (int16_t)a9_rd16(d + 0x14), (int16_t)a9_rd16(d + 0x16));
    { static int tl = -1; if (tl < 0) tl = getenv("DBZ_GLYPHTRACE") != NULL; if (tl && gx_frames == atoi(getenv("DBZ_GLYPHTRACE")) && c->r[2] == 16) { fprintf(stderr, "[gtrace] lr %08X sp %08X blocks:", c->r[14], c->r[13]); for (int i = 1; i <= 40; i++) fprintf(stderr, " %08X", arm9_ctx.trace[(arm9_ctx.trace_i - i) & 1023]); fprintf(stderr, "\n"); } }
    if (!rt_hd_text) return;
    flush_pending();
    uint32_t base = a9_rd32(d); int w = (int16_t)a9_rd16(d + 0x14), h = (int16_t)a9_rd16(d + 0x16);
    if (a9_rd32(d + 8) == 4 && a9_rd32(d + 4) != 768 && (base >> 24) == 2 && w >= 1 && h >= 1 && w <= 16 && h <= 16) {   /* a letter drawn into a cache (later copied by the blit) */
        uint32_t cell = base + (c->r[2] >> 3) * a9_rd32(d + 4) + c->r[3] * 4;
        if (log && gx_frames >= from) fprintf(stderr, "[atlas] cell %08X char %u w %d h %d colstride %u\n", cell, arg, w, h, a9_rd32(d + 4));
        int k; for (k = 0; k < natlas && atlas[k].addr != cell; k++) {}
        if (k == natlas) { if (natlas == NATLAS) k = (int)(atlas_rr++ % NATLAS); else natlas++; }
        atlas[k].addr = cell; atlas[k].ch = (uint16_t)arg; atlas[k].w = (uint8_t)w; atlas[k].h = (uint8_t)h;
        return;
    }
    int letter = (arg >= 33 && arg <= 126) || (arg >= 0xA1 && arg <= 0xFF);                     /* icons (button pictures) and spaces are not letters: they stay as the game drew them */
    if (a9_rd32(d + 4) != 768 || a9_rd32(d + 8) != 4 || (base >> 24) != 2 || w < 1 || h < 1 || w > 16 || h > 16) return;       /* not a text canvas */
    int ci = canvas_index(base); if (ci < 0) return;
    pend.active = 1; pend.canvas = ci; pend.x0 = (int)c->r[2]; pend.y0 = (int)c->r[3]; pend.w = w; pend.h = h;
    for (int yy = 0; yy < h; yy++) for (int xx = 0; xx < w; xx++) { int x = pend.x0 + xx, y = pend.y0 + yy; pend.before[yy * PEND_W + xx] = (x >= 0 && y >= 0 && x < 256 && y < 192) ? (uint8_t)canvas_nib(ci, nib_index(x, y)) : 0; }
    if (!letter) { pend.id = 0; nrun = 0; return; }           /* what it covers is no letter any more */
    if ((pend.id = same_shown(ci, pend.x0, pend.y0, w, h, (int)arg))) { note_letter(pend.id); return; }
    pend.id = next_id++;
    Inst *in = &inst[pend.id % NINST]; in->id = pend.id; in->ch = (uint16_t)arg; in->x = (int16_t)pend.x0; in->y = (int16_t)pend.y0; in->w = (uint8_t)w; in->h = (uint8_t)h; in->canvas = (uint8_t)ci; in->mono = 0; in->npix = 0; note_letter(pend.id);
}

/* label pictures (blitted like the digits): known by the hash of their pixels; drawn again as words in the bold font, fitted to the picture's pixels */
static const struct { uint32_t hash; uint8_t w, h; const char *text; } labels[] = {
    { 0x1B94BC68, 16, 8, "LV" }, { 0xBFB4C915, 16, 8, "HP" }, { 0xD0DBAB5E, 16, 8, "KI" },          /* battle panel, result screen */
    { 0xB7BE2BB0, 32, 8, "NEXT" }, { 0x46F6E1D5, 16, 8, "AP" }, { 0x48B7F32C, 8, 8, "+" },
    { 0xEA82F061, 112, 24, "BATTLE RESULTS" },                                                              /* result screen title */
};
#define NLABELS ((int)(sizeof labels / sizeof labels[0]))
#define LABEL_CH 0x100                             /* Inst.ch of a label: LABEL_CH + its index */

/* the canvas blit: r0 canvas, r1 x, r2 y (pixels), r3 width, [sp] height, [sp+4] source (rows of 8 pixels a word), [sp+8] source row length.
   A source that is a cached letter (see atlas) is a letter at (x, y): tagged like one the glyph routine drew. */
void rt_blit_hook(Cpu *c) {
    static int log = -1; if (log < 0) log = getenv("DBZ_BLITLOG") != NULL;
    uint32_t base = c->r[0], src = a9_rd32(c->r[13] + 4); int x = (int)c->r[1], y = (int)c->r[2], w = (int)c->r[3], h = (int)a9_rd32(c->r[13]);
    int k; for (k = 0; k < natlas && atlas[k].addr != src; k++) {}
    uint32_t hsh = 0x811C9DC5u; if (w >= 1 && w <= 256 && h >= 1 && h <= 64) { uint32_t sw = a9_rd32(c->r[13] + 8), rb = sw ? sw / 2 : (uint32_t)(w + 1) / 2;   /* FNV-1a of the source rows (4 bit pixels) */
        for (int yy = 0; yy < h; yy++) for (int b = 0; b < (w + 1) / 2; b++) hsh = (hsh ^ a9_rd8(src + (uint32_t)yy * rb + (uint32_t)b)) * 0x01000193u; }
    if (log) fprintf(stderr, "[blit] rf %llu canvas %08X x %d y %d w %d h %d src %08X srcw %u hash %08X -> %s %d\n", rt_frame_no, base, x, y, w, h, src, a9_rd32(c->r[13] + 8), hsh, k < natlas ? "char" : "-", k < natlas ? atlas[k].ch : 0);
    if (!rt_hd_text) return;
    flush_pending();
    if (w < 1 || h < 1 || (base >> 24) != 2) return;
    nrun = 0;
    int ch = k < natlas ? atlas[k].ch : 0, mono = 0, lab;
    for (lab = 0; lab < NLABELS && !(labels[lab].hash == hsh && labels[lab].w == w && labels[lab].h == h); lab++) {}
    if (lab < NLABELS && w <= PEND_W && h <= 32) { ch = LABEL_CH + lab; mono = MONO_LABEL; }
    if (!mono && (w > 16 || h > 16 || !((ch >= 33 && ch <= 126) || (ch >= 0xA1 && ch <= 0xFF)))) {
        /* a picture: it stays as the game draws it, also the digits (HP / KI / LV numbers, result screen; owner decision). Its pixels are no letters any more: with the
           tags of a text that was there before, a digit got holes in the shape of the old letters where the colours happened to be the same */
        uint32_t sw = a9_rd32(c->r[13] + 8), rb = sw ? sw / 2 : (uint32_t)(w + 1) / 2; int ci = -1; for (int i = 0; i < ncanvas; i++) if (cbase[i] == base) ci = i;
        if (ci >= 0 && w <= 256 && h <= 192) for (int yy = 0; yy < h; yy++) for (int xx = 0; xx < w; xx++) { int px = x + xx, py = y + yy; if (px < 0 || py < 0 || px >= 256 || py >= 192) continue;
            uint8_t b = a9_rd8(src + (uint32_t)yy * rb + (uint32_t)(xx >> 1)); if ((xx & 1) ? b >> 4 : b & 15) tag[ci][nib_index(px, py)] = 0; }
        return;
    }
    int ci = canvas_index(base); if (ci < 0) return;
    pend.active = 1; pend.canvas = ci; pend.x0 = x; pend.y0 = y; pend.w = w; pend.h = h;
    for (int yy = 0; yy < h; yy++) for (int xx = 0; xx < w; xx++) { int px = x + xx, py = y + yy; pend.before[yy * PEND_W + xx] = (px >= 0 && py >= 0 && px < 256 && py < 192) ? (uint8_t)canvas_nib(ci, nib_index(px, py)) : 0; }
    if ((pend.id = same_shown(ci, x, y, w, h, ch))) { if (!mono) note_letter(pend.id); return; }
    pend.id = next_id++;
    Inst *in = &inst[pend.id % NINST]; in->id = pend.id; in->ch = (uint16_t)ch; in->x = (int16_t)x; in->y = (int16_t)y; in->w = (uint8_t)w; in->h = (uint8_t)h; in->canvas = (uint8_t)ci; in->mono = (uint8_t)mono; in->npix = 0; if (!mono) note_letter(pend.id);
}

/* the canvas is copied to VRAM by DMA: remember which RAM range goes where, so the 2D renderer can find the canvas behind a layer */
void rt_text_note_dma(uint32_t src, uint32_t dst, uint32_t len) {
    { static int lg = -1; if (lg < 0) lg = getenv("DBZ_DMALOG") != NULL; if (lg && (dst >> 24) == 6 && (src >> 24) == 2) fprintf(stderr, "[dma] f %d %08X -> %08X len %X\n", gx_frames, src, dst, len); }
    if (!rt_hd_text || (dst >> 24) != 6 || (src >> 24) != 2 || len < 0x1000) return;
    for (int i = 0; i < ndma; i++) if (dma[i].dst == dst) { dma[i].src = src; dma[i].len = len; return; }
    if (ndma < 24) { dma[ndma].src = src; dma[ndma].dst = dst; dma[ndma].len = len; ndma++; }
}
/* VRAM bus address -> canvas (index) and the nibble index of the pixel; -1 if that VRAM is not a text canvas */
int rt_text_vram_pixel(uint32_t vram_addr, int nib, uint32_t *ni) {
    for (int i = 0; i < ndma; i++) if (vram_addr >= dma[i].dst && vram_addr < dma[i].dst + dma[i].len) {
        uint32_t r = dma[i].src + (vram_addr - dma[i].dst);
        for (int c = 0; c < ncanvas; c++) if (r >= cbase[c] && r < cbase[c] + CANVAS_BYTES) { *ni = (r - cbase[c]) * 2 + (uint32_t)nib; return c; }
    }
    return -1;
}
/* is the pixel (canvas c, nibble ni) a letter the HD text redraws, and does the displayed value still match what the glyph routine drew */
static uint8_t live[NINST];                     /* per frame: the letter still has most of its pixels in the canvas */
/* a pixel the glyph routine drew keeps its tag; it counts as a letter pixel while its own letter is alive, or - for a pixel that was only redrawn with the same value (the first
   pass of a line drawn twice, e.g. the blue name inside a battle message) and so still carries the tag of a letter that is gone - while it lies in the cell of a live letter */
static uint8_t cover[MAXC][CANVAS_NIB];
int rt_text_under(int c, uint32_t ni) { return bef[c][ni]; }
int rt_text_tagged(int c, uint32_t ni, int shown) { uint32_t t = tag[c][ni]; return t && (int)(t & 15) == shown && ((live[(t >> 4) % NINST] && inst[(t >> 4) % NINST].id == (t >> 4)) || cover[c][ni]); }
void rt_text_begin_frame(void) {
    if (!rt_hd_text) return;
    flush_pending();
    static uint16_t valid[NINST]; memset(valid, 0, sizeof valid);
    for (int c = 0; c < ncanvas; c++) for (uint32_t ni = 0; ni < CANVAS_NIB; ni++) { uint32_t t = tag[c][ni]; if (!t) continue; if (canvas_nib(c, ni) != (int)(t & 15)) { tag[c][ni] = 0; continue; }   /* overwritten: no letter's pixel any more, also when the same value comes back later */
        if (inst[(t >> 4) % NINST].id == (t >> 4)) valid[(t >> 4) % NINST]++; }
    for (int i = 0; i < NINST; i++) live[i] = inst[i].npix && valid[i] * 10 >= inst[i].npix * 7;
    memset(cover, 0, sizeof cover);
    for (int i = 0; i < NINST; i++) if (live[i]) { const Inst *q = &inst[i]; for (int yy = -1; yy <= q->h; yy++) for (int xx = -1; xx <= q->w; xx++) { int x = q->x + xx, y = q->y + yy;   /* 1 px around: the outline passes of the letter */ if (x >= 0 && y >= 0 && x < 256 && y < 192) cover[q->canvas][nib_index(x, y)] = 1; } }
}

/* snapshots: which letters the game drew where (so HD text is right in the first frame after a load) */
void text_snap(Snap *s) {
    SNAP(s, cbase); SNAP(s, ncanvas); SNAP(s, tag); SNAP(s, bef); SNAP(s, inst); SNAP(s, next_id); SNAP(s, pend); SNAP(s, dma); SNAP(s, ndma);
    SNAP(s, atlas); SNAP(s, natlas); SNAP(s, atlas_rr);
    SNAP_OK(s, ncanvas >= 0 && ncanvas <= MAXC && ndma >= 0 && ndma <= 24 && natlas >= 0 && natlas <= NATLAS);
    SNAP_OK(s, next_id >= 1 && next_id < 1u << 28);              /* a tag holds 28 bits of it */
    SNAP_OK(s, !pend.active || (pend.canvas >= 0 && pend.canvas < MAXC && pend.w >= 0 && pend.w <= PEND_W && pend.h >= 0 && pend.h <= 32));
    for (int i = 0; i < NINST; i++) SNAP_OK(s, inst[i].canvas < MAXC && pass_dir(&inst[i]) <= 9 && (inst[i].mono & 15) <= MONO_LABEL);
    if (s->loading) {                              /* one made before 0.6.3 has no pass links (Inst.mono bits 4-7): found again from the order of the ids, which a first drawing gives out one by one */
        nrun = 0; int linked = 0; for (int i = 0; i < NINST; i++) linked |= pass_dir(&inst[i]);
        if (!linked) for (uint32_t id = next_id > NINST ? next_id - NINST : 1; id < next_id; id++) { const Inst *q = &inst[id % NINST]; if (q->id == id && q->canvas < MAXC && !q->mono) note_letter(id); else nrun = 0; }
        nrun = 0;
    }
}

/* ---- fonts ---- */
static stbtt_fontinfo font; static unsigned char *font_data; static int font_state;           /* 0 = not tried, 1 = ok, -1 = none */
static unsigned char wtab0[4096], wtab1[2816]; static int wtab_ok;
static const char *font_paths[] = { "C:/Windows/Fonts/segoeui.ttf", "C:/Windows/Fonts/arial.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/dejavu/DejaVuSans.ttf",
                                    "/usr/share/fonts/TTF/DejaVuSans.ttf", "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf", "/usr/share/fonts/noto/NotoSans-Regular.ttf", NULL };
void rt_text_set_datadir(const char *dir) {
    char p[800]; FILE *f; wtab_ok = 0;
    snprintf(p, sizeof p, "%s/data/latin0.fnt", dir); if ((f = fopen(p, "rb"))) { size_t n = fread(wtab0, 1, sizeof wtab0, f); fclose(f); wtab_ok = n == sizeof wtab0; }
    snprintf(p, sizeof p, "%s/data/latin1.fnt", dir); if ((f = fopen(p, "rb"))) { size_t n = fread(wtab1, 1, sizeof wtab1, f); fclose(f); wtab_ok &= n == sizeof wtab1; }
}
static const char *font_used = "none";
static int load_font(void) {
    if (font_state) return font_state > 0;
    font_state = -1;
    const char *env = getenv("DBZ_FONT");
    for (int i = -1; i < 8; i++) {
        const char *p = i < 0 ? env : font_paths[i]; if (!p) { if (i >= 0) break; continue; }
        FILE *f = fopen(p, "rb"); if (!f) continue;
        fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
        if (sz < 1000 || sz > 40 * 1024 * 1024) { fclose(f); continue; }
        font_data = malloc((size_t)sz); if (!font_data || fread(font_data, 1, (size_t)sz, f) != (size_t)sz) { fclose(f); free(font_data); font_data = NULL; continue; }
        fclose(f);
        if (stbtt_InitFont(&font, font_data, stbtt_GetFontOffsetForIndex(font_data, 0))) { font_state = 1; font_used = p; return 1; }       /* only trusted system fonts are loaded (stb_truetype does no range checks) */
        free(font_data); font_data = NULL;
    }
    return 0;
}

const char *rt_text_font_path(void) { load_font(); return font_used; }      /* for the bug report */

/* The game draws outlined / shadowed text by drawing the same letter several times 1 px apart (the name in the battle panel: up, left, right, down in
   the outline colour, then the fill in the middle). Each pass is a glyph instance; drawn one by one at hi-res they gave stacked copies and stray dots
   (the dot of an "i" left and right of it). So: the last one drawn is the letter, the earlier passes (linked by note_letter) become one outline (3 or more
   directions) or a shadow (1 or 2) around the TrueType glyph. */
/* colour of the pixels that still carry one of these tags (most frequent), from the picture with the letters; -1 if none */
static int64_t tagged_colour(int c, const uint32_t *ids, int nids, int x0, int y0, int w, int h, const uint32_t *with_text, int hofs, int vofs) {
    uint32_t cols[64]; int cnt[64], n = 0;
    for (int yy = 0; yy < h; yy++) for (int xx = 0; xx < w; xx++) {
        int x = x0 + xx, y = y0 + yy; if (x < 0 || y < 0 || x >= 256 || y >= 192) continue;
        uint32_t t = tag[c][nib_index(x, y)] >> 4; int k; for (k = 0; k < nids && ids[k] != t; k++) {} if (k == nids) continue;
        int sx = (x - hofs) & 255, sy = (y - vofs) & 255; if (sy >= 192) continue;
        uint32_t col = with_text[sy * 256 + sx] & 0xFFFFFF; for (k = 0; k < n && cols[k] != col; k++) {}
        if (k < n) cnt[k]++; else if (n < 64) { cols[n] = col; cnt[n++] = 1; }
    }
    int b = -1; for (int k = 0; k < n; k++) if (b < 0 || cnt[k] > cnt[b]) b = k;
    return b < 0 ? -1 : (int64_t)cols[b];
}
static void blend_px(uint32_t *hr, int W, int H, int X, int Y, int a, uint32_t col) {
    if (!a || X < 0 || Y < 0 || X >= W || Y >= H) return;
    uint32_t o = hr[Y * W + X], cr = (col >> 16) & 255, cg = (col >> 8) & 255, cb = col & 255;
    uint32_t r = (((o >> 16) & 255) * (255 - a) + cr * a) / 255, g = (((o >> 8) & 255) * (255 - a) + cg * a) / 255, b = ((o & 255) * (255 - a) + cb * a) / 255;
    hr[Y * W + X] = r << 16 | g << 8 | b;
}

/* a bold face for the picture digits of the battle panel (they are bold blocks); the normal font if there is none */
static stbtt_fontinfo font_b; static unsigned char *font_b_data; static int font_b_state;
static const stbtt_fontinfo *bold_font(void) {
    static const char *paths[] = { "C:/Windows/Fonts/segoeuib.ttf", "C:/Windows/Fonts/arialbd.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", "/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf",
                                   "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf", "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf", "/usr/share/fonts/noto/NotoSans-Bold.ttf", NULL };
    if (!font_b_state) {
        font_b_state = -1;
        for (int i = 0; paths[i] && font_b_state < 0; i++) {
            FILE *f = fopen(paths[i], "rb"); if (!f) continue;
            fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
            if (sz < 1000 || sz > 40 * 1024 * 1024) { fclose(f); continue; }
            font_b_data = malloc((size_t)sz); if (!font_b_data || fread(font_b_data, 1, (size_t)sz, f) != (size_t)sz) { fclose(f); free(font_b_data); font_b_data = NULL; continue; }
            fclose(f);
            if (stbtt_InitFont(&font_b, font_b_data, stbtt_GetFontOffsetForIndex(font_b_data, 0))) font_b_state = 1; else { free(font_b_data); font_b_data = NULL; }
        }
    }
    return font_b_state > 0 ? &font_b : &font;
}
/* a picture digit (battle panel: a 5 x 5 block digit with a 1 px outline): the TrueType digit is fitted to the fill pixels the instance still owns
   and gets an outline in the colour of its outline pixels */
static void draw_mono(const Inst *in, uint32_t id, uint32_t *hr, int S, const uint32_t *with_text, int hofs, int vofs) {
    int W = 256 * S, H = 192 * S, c = in->canvas;
    int cnt[16] = {0}, edge[16] = {0}, x0 = 999, y0 = 999, x1 = -1, y1 = -1;
    for (int yy = 0; yy < in->h; yy++) for (int xx = 0; xx < in->w; xx++) {
        int x = in->x + xx, y = in->y + yy; if (x < 0 || y < 0 || x >= 256 || y >= 192) continue;
        uint32_t t = tag[c][nib_index(x, y)]; if ((t >> 4) != id) continue;
        cnt[t & 15]++; if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y;
    }
    if (x1 < 0) return;
    for (int yy = 0; yy < in->h; yy++) for (int xx = 0; xx < in->w; xx++) {   /* the outline: the value on the edge of the owned area */
        int x = in->x + xx, y = in->y + yy; if (x < 0 || y < 0 || x >= 256 || y >= 192) continue;
        uint32_t t = tag[c][nib_index(x, y)]; if ((t >> 4) == id && (x == x0 || x == x1 || y == y0 || y == y1)) edge[t & 15]++;
    }
    int ov = 0, fv = 0; for (int v = 1; v < 16; v++) if (edge[v] > edge[ov]) ov = v;
    for (int v = 1; v < 16; v++) if (v != ov && cnt[v] > cnt[fv]) fv = v;
    if (!fv) { fv = ov; ov = 0; }
    int fx0 = 999, fy0 = 999, fx1 = -1, fy1 = -1; uint32_t fcol = 0xFFFFFF, ocol = 0; int have_o = 0;
    for (int yy = 0; yy < in->h; yy++) for (int xx = 0; xx < in->w; xx++) {
        int x = in->x + xx, y = in->y + yy; if (x < 0 || y < 0 || x >= 256 || y >= 192) continue;
        uint32_t t = tag[c][nib_index(x, y)]; if ((t >> 4) != id) continue;
        int sx = (x - hofs) & 255, sy = (y - vofs) & 255; if (sy >= 192) continue;
        if (ov && (int)(t & 15) == ov) { ocol = with_text[sy * 256 + sx] & 0xFFFFFF; have_o = 1; continue; }
        if ((int)(t & 15) == fv) fcol = with_text[sy * 256 + sx] & 0xFFFFFF;      /* the fill: every value but the outline's (a word can be shaded), coloured by the most frequent */
        if (x < fx0) fx0 = x; if (x > fx1) fx1 = x; if (y < fy0) fy0 = y; if (y > fy1) fy1 = y;
    }
    if (fx1 < 0) return;
    const stbtt_fontinfo *f = bold_font();
    char one[2] = { (char)in->ch, 0 }; const char *txt = in->ch >= LABEL_CH ? labels[(in->ch - LABEL_CH) % NLABELS].text : one; int label = in->ch >= LABEL_CH;
    /* the ink box of the text in font units (letters side by side at their advance) */
    int ux0 = 1 << 30, uy0 = 1 << 30, ux1 = -(1 << 30), uy1 = -(1 << 30), pen = 0;
    for (const char *p = txt; *p; p++) {
        int adv, lsb, gx0, gy0, gx1, gy1; stbtt_GetCodepointHMetrics(f, (unsigned char)*p, &adv, &lsb);
        if (stbtt_GetCodepointBox(f, (unsigned char)*p, &gx0, &gy0, &gx1, &gy1)) { if (pen + gx0 < ux0) ux0 = pen + gx0; if (pen + gx1 > ux1) ux1 = pen + gx1; if (gy0 < uy0) uy0 = gy0; if (gy1 > uy1) uy1 = gy1; }
        pen += adv + (p[1] ? stbtt_GetCodepointKernAdvance(f, (unsigned char)p[0], (unsigned char)p[1]) : 0);
    }
    if (ux1 <= ux0 || uy1 <= uy0) return;
    float fw = (float)(fx1 - fx0 + 1 + (have_o ? 1 : 0)) * S, fh = (float)(fy1 - fy0 + 1 + (have_o ? 1 : 0)) * S;
    if (!label) { fw = (float)(fx1 - fx0 + 2) * S; fh = (float)(fy1 - fy0 + 2) * S; }   /* a digit: as before (the fill plus half the outline on each side) */   /* the fill (plus half the outline on each side): as big as the game's */
    float sc = fh / (float)(uy1 - uy0), scx = sc;
    if (label) { scx = fw / (float)(ux1 - ux0); if (scx > sc * 1.3f) scx = sc * 1.3f; if (scx < sc * 0.45f) scx = sc * 0.45f; }   /* a word fills its picture's width */
    else if ((ux1 - ux0) * scx > fw * 1.05f) scx = fw * 1.05f / (float)(ux1 - ux0);
    int bw = (int)((ux1 - ux0) * scx) + 3, bh = (int)((uy1 - uy0) * sc) + 3; if (bw <= 0 || bh <= 0 || bw > 1024 || bh > 256) return;
    unsigned char *bm = calloc((size_t)bw * bh, 1); if (!bm) return;
    pen = 0;
    for (const char *p = txt; *p; p++) {                     /* each letter into the word's bitmap (the strongest coverage where they touch) */
        int cp = (unsigned char)*p, adv, lsb; stbtt_GetCodepointHMetrics(f, cp, &adv, &lsb);
        int cx0, cy0, cx1, cy1; stbtt_GetCodepointBitmapBox(f, cp, scx, sc, &cx0, &cy0, &cx1, &cy1);
        int cw = cx1 - cx0, chh = cy1 - cy0;
        if (cw > 0 && chh > 0 && cw <= 512 && chh <= 256) {
            unsigned char *g = malloc((size_t)cw * chh);
            if (g) { stbtt_MakeCodepointBitmap(f, g, cw, chh, cw, scx, sc, cp);
                int dx = (int)((pen - ux0) * scx) + cx0 + 1, dy = (int)(uy1 * sc) + cy0 + 1;
                for (int yy = 0; yy < chh; yy++) for (int xx = 0; xx < cw; xx++) { int X = dx + xx, Y = dy + yy; if (X < 0 || Y < 0 || X >= bw || Y >= bh) continue; unsigned char *t = &bm[Y * bw + X]; if (*t < g[yy * cw + xx]) *t = g[yy * cw + xx]; }
                free(g); }
        }
        pen += adv + (p[1] ? stbtt_GetCodepointKernAdvance(f, cp, (unsigned char)p[1]) : 0);
    }
    int sh0 = (have_o || !label) ? S / 2 : 0, ox = (fx0 - hofs) * S - sh0 + (int)((fw - bw) / 2), oy = (fy0 - vofs) * S - sh0 + (int)((fh - bh) / 2);
    if (have_o && ocol != fcol) {
        int R = (S + 1) / 2, mw = bw + 2 * R, mh = bh + 2 * R; unsigned char *m = calloc((size_t)mw * mh, 1);
        if (m) {
            for (int yy = 0; yy < bh; yy++) for (int xx = 0; xx < bw; xx++) { int a = bm[yy * bw + xx]; if (!a) continue;
                for (int dy = -R; dy <= R; dy++) for (int dx = -R; dx <= R; dx++) if (dx * dx + dy * dy <= R * R + R / 2) { unsigned char *t = &m[(yy + R + dy) * mw + xx + R + dx]; if (*t < a) *t = (unsigned char)a; } }
            for (int yy = 0; yy < mh; yy++) for (int xx = 0; xx < mw; xx++) blend_px(hr, W, H, ox - R + xx, oy - R + yy, m[yy * mw + xx], ocol);
            free(m);
        }
    }
    for (int yy = 0; yy < bh; yy++) for (int xx = 0; xx < bw; xx++) blend_px(hr, W, H, ox + xx, oy + yy, bm[yy * bw + xx], fcol);
    free(bm);
}

/* a word that the game shows as a 3D texture (the "Victory!!" banner): drawn again at S times the texture's size from the bold font.
   col / alpha: the DS texels (w x h, alpha 0..31). The outline colour is the one on the edge of the shape, the fill rows keep the game's colours
   top to bottom (it shades them), slant leans the word. out: w*S x h*S texels, alpha (0..31) << 16 | 15 bit colour. Returns 0 if it cannot. */
static uint16_t mix15(uint16_t a, uint16_t b, int k) {           /* b over a, k = 0..255 */
    int r = ((a & 31) * (255 - k) + (b & 31) * k) / 255, g = (((a >> 5) & 31) * (255 - k) + ((b >> 5) & 31) * k) / 255, bl = (((a >> 10) & 31) * (255 - k) + ((b >> 10) & 31) * k) / 255;
    return (uint16_t)(r | g << 5 | bl << 10);
}
int rt_text_label_texture(const char *txt, float slant, int w, int h, int S, const uint16_t *col, const uint8_t *alpha, uint32_t *out) {
    if (!load_font() || w <= 0 || h <= 0 || S < 1) return 0;
    const stbtt_fontinfo *f = bold_font();
    #define OPQ(x, y) ((x) >= 0 && (y) >= 0 && (x) < w && (y) < h && alpha[(y) * w + (x)] >= 16)
    uint16_t ec[64]; int en[64], ne = 0;                          /* the outline: the most frequent colour on the edge of the shape */
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) if (OPQ(x, y) && (!OPQ(x - 1, y) || !OPQ(x + 1, y) || !OPQ(x, y - 1) || !OPQ(x, y + 1))) {
        uint16_t c = col[y * w + x]; int k; for (k = 0; k < ne && ec[k] != c; k++) {} if (k < ne) en[k]++; else if (ne < 64) { ec[ne] = c; en[ne++] = 1; } }
    if (!ne) return 0;
    int b = 0; for (int k = 1; k < ne; k++) if (en[k] > en[b]) b = k; uint16_t ocol = ec[b];
    int fx0 = w, fy0 = h, fx1 = -1, fy1 = -1;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) if (OPQ(x, y) && col[y * w + x] != ocol) { if (x < fx0) fx0 = x; if (x > fx1) fx1 = x; if (y < fy0) fy0 = y; if (y > fy1) fy1 = y; }
    if (fx1 < 0) return 0;
    uint16_t rowc[256]; int nr = fy1 - fy0 + 1; if (nr > 256) return 0;
    for (int y = fy0; y <= fy1; y++) {                            /* each fill row: its most frequent colour (a row without fill takes the one above) */
        uint16_t rc[32]; int rn[32], n = 0;
        for (int x = 0; x < w; x++) if (OPQ(x, y) && col[y * w + x] != ocol) { uint16_t c = col[y * w + x]; int k; for (k = 0; k < n && rc[k] != c; k++) {} if (k < n) rn[k]++; else if (n < 32) { rc[n] = c; rn[n++] = 1; } }
        int bb = 0; for (int k = 1; k < n; k++) if (rn[k] > rn[bb]) bb = k;
        rowc[y - fy0] = n ? rc[bb] : (y > fy0 ? rowc[y - fy0 - 1] : ocol);
    }
    #undef OPQ
    /* the ink box of the word in font units */
    int ux0 = 1 << 30, uy0 = 1 << 30, ux1 = -(1 << 30), uy1 = -(1 << 30), pen = 0;
    for (const char *p = txt; *p; p++) { int adv, lsb, gx0, gy0, gx1, gy1; stbtt_GetCodepointHMetrics(f, (unsigned char)*p, &adv, &lsb);
        if (stbtt_GetCodepointBox(f, (unsigned char)*p, &gx0, &gy0, &gx1, &gy1)) { if (pen + gx0 < ux0) ux0 = pen + gx0; if (pen + gx1 > ux1) ux1 = pen + gx1; if (gy0 < uy0) uy0 = gy0; if (gy1 > uy1) uy1 = gy1; }
        pen += adv + (p[1] ? stbtt_GetCodepointKernAdvance(f, (unsigned char)p[0], (unsigned char)p[1]) : 0); }
    if (ux1 <= ux0 || uy1 <= uy0) return 0;
    int W = w * S, H = h * S, R = (3 * S + 2) / 4;                 /* the game's outline is one texel outside the fill */
    float bx0 = (fx0 - 0.5f) * S, by0 = (fy0 - 0.5f) * S, fw = (fx1 - fx0 + 2.0f) * S, fh = (fy1 - fy0 + 2.0f) * S;   /* the fill plus half the outline on each side */
    float sc = fh / (float)(uy1 - uy0), up = fw - fh * slant; if (up < fw * 0.5f) up = fw * 0.5f;
    float scx = up / (float)(ux1 - ux0); if (scx > sc * 1.4f) scx = sc * 1.4f; if (scx < sc * 0.45f) scx = sc * 0.45f;
    unsigned char *cov = calloc((size_t)W * H, 1), *ring = calloc((size_t)W * H, 1); if (!cov || !ring) { free(cov); free(ring); return 0; }
    float inkw = (ux1 - ux0) * scx, lean = fh * slant, ox = bx0 + (fw - inkw - lean) / 2;
    pen = 0;
    for (const char *p = txt; *p; p++) {
        int cp = (unsigned char)*p, adv, lsb; stbtt_GetCodepointHMetrics(f, cp, &adv, &lsb);
        int cx0, cy0, cx1, cy1; stbtt_GetCodepointBitmapBox(f, cp, scx, sc, &cx0, &cy0, &cx1, &cy1);
        int cw = cx1 - cx0, chh = cy1 - cy0;
        if (cw > 0 && chh > 0 && cw <= 1024 && chh <= 1024) {
            unsigned char *g = malloc((size_t)cw * chh);
            if (g) { stbtt_MakeCodepointBitmap(f, g, cw, chh, cw, scx, sc, cp);
                for (int yy = 0; yy < chh; yy++) {
                    float Y = by0 + uy1 * sc + cy0 + yy, d = (by0 + fh - Y) * slant;   /* lean: the higher, the further right */
                    for (int xx = 0; xx < cw; xx++) { int a = g[yy * cw + xx]; if (!a) continue;
                        float X = ox + (pen - ux0) * scx + cx0 + xx + d; int xi = (int)floorf(X), yi = (int)Y; float fr = X - xi;
                        if (yi < 0 || yi >= H) continue;
                        for (int k = 0; k < 2; k++) { int xk = xi + k; if (xk < 0 || xk >= W) continue; int v = cov[yi * W + xk] + (int)(a * (k ? fr : 1 - fr) + 0.5f); cov[yi * W + xk] = (unsigned char)(v > 255 ? 255 : v); } }
                }
                free(g); }
        }
        pen += adv + (p[1] ? stbtt_GetCodepointKernAdvance(f, cp, (unsigned char)p[1]) : 0);
    }
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { int a = cov[y * W + x]; if (!a) continue;
        for (int dy = -R; dy <= R; dy++) for (int dx = -R; dx <= R; dx++) if (dx * dx + dy * dy <= R * R + R / 2) { int X = x + dx, Y = y + dy; if (X < 0 || Y < 0 || X >= W || Y >= H) continue; if (ring[Y * W + X] < a) ring[Y * W + X] = (unsigned char)a; } }
    for (int y = 0; y < H; y++) {
        int r = (int)((y - by0) * nr / fh); if (r < 0) r = 0; if (r >= nr) r = nr - 1;
        for (int x = 0; x < W; x++) {
            int a = cov[y * W + x], o = ring[y * W + x], al = a > o ? a : o;
            uint16_t c = mix15(ocol, rowc[r], o ? a * 255 / o : 255);
            out[y * W + x] = (uint32_t)((al * 31 + 127) / 255) << 16 | c;
        }
    }
    free(cov); free(ring); return 1;
}

/* draws every live letter of the canvas behind layer BG1 of one screen into the hi-res picture hr (S times the DS size).
   with_text / without_text: the DS-size pictures with and without the tagged pixels (the letter colour is taken from where they differ). scroll: the layer's offset. */
void rt_text_draw(int c, uint32_t *hr, int S, const uint32_t *with_text, const uint32_t *without_text, int hofs, int vofs) {
    if (c < 0 || c >= ncanvas || !load_font()) return;
    int W = 256 * S, H = 192 * S;
    static uint32_t passes[NINST]; int npasses = 0; for (int i = 0; i < NINST; i++) if (inst[i].id && inst[i].canvas == c && pass_dir(&inst[i])) passes[npasses++] = inst[i].id;
    for (uint32_t id = next_id > NINST ? next_id - NINST : 1; id < next_id; id++) {   /* oldest first; ids are consecutive, the table keeps the last NINST */
        Inst *in = &inst[id % NINST]; if (in->id != id || in->canvas != c || !live[id % NINST]) continue;
        { static int il = -1; if (il < 0) il = getenv("DBZ_INSTLOG") != NULL; if (il) fprintf(stderr, "[inst] rf %llu id %u ch %u x %d y %d w %d h %d npix %u mono %d pass %d\n", rt_frame_no, id, in->ch, in->x, in->y, in->w, in->h, in->npix, in->mono & MONO_LABEL, pass_dir(in)); }
        if (pass_dir(in)) continue;                            /* an outline / shadow pass: drawn with its letter */
        if (in->mono & MONO_LABEL) { draw_mono(in, id, hr, S, with_text, hofs, vofs); continue; }
        int sx0 = in->x - hofs, sy0 = in->y - vofs;
        /* the passes of this letter: their directions, and ids for the colour (a pass of an earlier drawing at the same place owns no pixels any more) */
        uint32_t pid[16]; int pdx[8], pdy[8], np = 0, npid = 0;
        for (int i = 0; i < npasses; i++) {
            const Inst *q = &inst[passes[i] % NINST]; if (!is_pass_of(q, in)) continue;
            int dx = q->x - in->x, dy = q->y - in->y, k; for (k = 0; k < np && (pdx[k] != dx || pdy[k] != dy); k++) {}
            if (k == np && np < 8) { pdx[np] = dx; pdy[np++] = dy; }
            if (npid < 16) pid[npid++] = q->id;
        }
        /* colour: the pixels the letter itself still owns; otherwise the pixel of its cell that differs most from the picture without the letters */
        uint32_t col = 0xFFFFFF; int64_t tc = tagged_colour(c, &id, 1, in->x, in->y, in->w, in->h, with_text, hofs, vofs);
        if (tc >= 0) col = (uint32_t)tc;
        else {
            int best = -1, bd = 0;
            for (int yy = 0; yy < in->h; yy++) for (int xx = 0; xx < in->w; xx++) {
                int x = (sx0 + xx) & 255, y = (sy0 + yy) & 255; if (y >= 192) continue; uint32_t a = with_text[y * 256 + x], b = without_text[y * 256 + x];
                int d = abs((int)((a >> 16) & 255) - (int)((b >> 16) & 255)) + abs((int)((a >> 8) & 255) - (int)((b >> 8) & 255)) + abs((int)(a & 255) - (int)(b & 255));
                if (d > bd) { bd = d; best = y * 256 + x; col = a & 0xFFFFFF; }
            }
            if (best < 0) continue;
        }
        int64_t oc = np ? tagged_colour(c, pid, npid, in->x - 1, in->y - 1, in->w + 2, in->h + 2, with_text, hofs, vofs) : -1;
        /* the game's advance for this letter, to keep its spacing */
        int adv = 0; if (wtab_ok && in->ch < 256) adv = in->h >= 12 ? wtab0[in->ch] : in->h == 10 ? wtab1[in->ch] : 0;
        int cp = in->ch; if (cp == 32 || cp < 32) continue;
        float sc = stbtt_ScaleForMappingEmToPixels(&font, in->h * S * 1.0f);
        int ttf_adv, lsb; stbtt_GetCodepointHMetrics(&font, cp, &ttf_adv, &lsb);
        float scx = sc; if (adv > 0) { float want = adv * S, have = ttf_adv * sc; float f = have > 0 ? want / have : 1.0f; if (f < 0.75f) f = 0.75f; if (f > 1.15f) f = 1.15f; scx = sc * f; }
        int bx0, by0, bx1, by1; stbtt_GetCodepointBitmapBox(&font, cp, scx, sc, &bx0, &by0, &bx1, &by1);
        int bw = bx1 - bx0, bh = by1 - by0; if (bw <= 0 || bh <= 0 || bw > 256 || bh > 256) continue;
        unsigned char *bm = malloc((size_t)bw * bh); if (!bm) continue;
        stbtt_MakeCodepointBitmap(&font, bm, bw, bh, bw, scx, sc, cp);
        int base_y = sy0 * S + (int)(in->h * S * 0.78f);        /* baseline inside the cell */
        int ox = sx0 * S + (int)(((adv > 0 ? adv * S : (int)(ttf_adv * scx)) - (int)(ttf_adv * scx)) / 2) + bx0, oy = base_y + by0;
        if (oc >= 0 && (uint32_t)oc != col) {                 /* outline (3+ directions) or shadow: one mask, the strongest coverage per pixel, blended once */
            int R = (S + 1) / 2, mw = bw + 2 * R, mh = bh + 2 * R; unsigned char *m = calloc((size_t)mw * mh, 1);
            if (m) {
                for (int yy = 0; yy < bh; yy++) for (int xx = 0; xx < bw; xx++) {
                    int a = bm[yy * bw + xx]; if (!a) continue;
                    if (np >= 3) { for (int dy = -R; dy <= R; dy++) for (int dx = -R; dx <= R; dx++) if (dx * dx + dy * dy <= R * R + R / 2) { unsigned char *t = &m[(yy + R + dy) * mw + xx + R + dx]; if (*t < a) *t = (unsigned char)a; } }
                    else for (int k = 0; k < np; k++) { int dx = pdx[k] * R, dy = pdy[k] * R; unsigned char *t = &m[(yy + R + dy) * mw + xx + R + dx]; if (*t < a) *t = (unsigned char)a; }
                }
                for (int yy = 0; yy < mh; yy++) for (int xx = 0; xx < mw; xx++) blend_px(hr, W, H, ox - R + xx, oy - R + yy, m[yy * mw + xx], (uint32_t)oc);
                free(m);
            }
        }
        for (int yy = 0; yy < bh; yy++) for (int xx = 0; xx < bw; xx++) blend_px(hr, W, H, ox + xx, oy + yy, bm[yy * bw + xx], col);
        free(bm);
    }
}

/* ---- text for the window's own panels (cheat list, controls, dialogs; src/app/ui.c): the same system font, drawn into a 0xAARRGGBB picture ---- */
static int utf8_next(const char **ps) {
    const unsigned char *p = (const unsigned char *)*ps; int c = *p++;
    if (c >= 0xF0 && (p[0] & 0xC0) == 0x80 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) { c = (c & 7) << 18 | (p[0] & 63) << 12 | (p[1] & 63) << 6 | (p[2] & 63); p += 3; }
    else if (c >= 0xE0 && (p[0] & 0xC0) == 0x80 && (p[1] & 0xC0) == 0x80) { c = (c & 15) << 12 | (p[0] & 63) << 6 | (p[1] & 63); p += 2; }
    else if (c >= 0xC0 && (p[0] & 0xC0) == 0x80) { c = (c & 31) << 6 | (p[0] & 63); p += 1; }
    *ps = (const char *)p; return c;
}
int rt_ui_text_width(float px, const char *s) {
    if (!load_font() || !s) return (int)(s ? strlen(s) * px * 0.5f : 0);
    float sc = stbtt_ScaleForPixelHeight(&font, px), x = 0; int prev = 0;
    while (*s) { int cp = utf8_next(&s), adv, lsb; stbtt_GetCodepointHMetrics(&font, cp, &adv, &lsb); if (prev) x += sc * stbtt_GetCodepointKernAdvance(&font, prev, cp); x += adv * sc; prev = cp; }
    return (int)(x + 0.5f);
}
int rt_ui_text(uint32_t *buf, int W, int H, int x, int y, float px, uint32_t rgb, const char *s) {   /* y = top of the line; returns the width */
    if (!load_font() || !s) return 0;
    float sc = stbtt_ScaleForPixelHeight(&font, px), fx = (float)x; int asc, desc, gap, prev = 0; stbtt_GetFontVMetrics(&font, &asc, &desc, &gap);
    int base = y + (int)(asc * sc + 0.5f);
    static unsigned char bm[256 * 256];
    while (*s) {
        int cp = utf8_next(&s), adv, lsb; stbtt_GetCodepointHMetrics(&font, cp, &adv, &lsb);
        if (prev) fx += sc * stbtt_GetCodepointKernAdvance(&font, prev, cp);
        int x0, y0, x1, y1; float sub = fx - (int)fx; stbtt_GetCodepointBitmapBoxSubpixel(&font, cp, sc, sc, sub, 0, &x0, &y0, &x1, &y1);
        int bw = x1 - x0, bh = y1 - y0;
        if (bw > 0 && bh > 0 && bw <= 256 && bh <= 256) {
            stbtt_MakeCodepointBitmapSubpixel(&font, bm, bw, bh, bw, sc, sc, sub, 0, cp);
            for (int j = 0; j < bh; j++) { int Y = base + y0 + j; if (Y < 0 || Y >= H) continue;
                for (int i = 0; i < bw; i++) { int X = (int)fx + x0 + i, a = bm[j * bw + i]; if (X < 0 || X >= W || !a) continue;
                    uint32_t d = buf[Y * W + X]; int da = d >> 24;
                    uint32_t r = (((rgb >> 16) & 255) * a + ((d >> 16) & 255) * (255 - a)) / 255, g = (((rgb >> 8) & 255) * a + ((d >> 8) & 255) * (255 - a)) / 255, b = ((rgb & 255) * a + (d & 255) * (255 - a)) / 255;
                    int na = a + da * (255 - a) / 255;
                    buf[Y * W + X] = (uint32_t)na << 24 | r << 16 | g << 8 | b; } }
        }
        fx += adv * sc; prev = cp;
    }
    return (int)(fx - x + 0.5f);
}
