/* Debug software renderer for the two 2D engines (no 3D layer yet). Writes PPM files. GPL-3.0-or-later. */
#include "machine.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

void rt_video_state(const uint8_t **io, const uint8_t **pal, const uint8_t **vram, const uint8_t **oam);

static const uint8_t *g_io, *g_pal, *g_vram, *g_oam, *g_banks;   /* g_vram: per-region view for BG/OBJ, g_banks: raw banks in LCDC layout */
const uint8_t *rt_vram_banks(void);
extern unsigned long long rt_frame_no;
static int dbg_on, env_ready; static uint32_t layer_mask = 0xFFFFFFFFu;   /* DBZ_DBG / DBZ_LAYERS, read once */
uint32_t *rt_hires_buf[2]; int rt_hires_scale = 1, rt_hires_has[2];
static int skip_text, text_canvas[2][4];                      /* HD text: leave the tagged letter pixels out; the canvas behind each BG layer of each engine (-1: none) */
static uint8_t *m3d_out;
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32l(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint32_t rgb(uint16_t c) { uint32_t r = (c & 31) << 3, g = ((c >> 5) & 31) << 3, b = ((c >> 10) & 31) << 3; return (r << 16) | (g << 8) | b; }

typedef struct { uint32_t col, col2; uint8_t prio, set, layer, layer2, alpha; } Px;   /* top pixel + the pixel below it (second blend target); layer 0-3 BG, 4 OBJ, 5 backdrop */
static void put(Px *p, uint32_t col, int prio, int layer) {
    if (p->set) { p->col2 = p->col; p->layer2 = p->layer; } else p->layer2 = 5;
    p->col = col; p->prio = (uint8_t)prio; p->set = 1; p->layer = (uint8_t)layer; p->alpha = 31;
}

/* Extended palettes live in VRAM banks E-H; the game uploads them through LCDC addresses while the banks are in LCDC mode. */
static const uint8_t *extpal_ptr(int eng, int obj, uint32_t byteoff) {
    uint32_t vcnt = 0x240;
    if (!eng && !obj) {                                         /* BG ext palette, engine A: E (64K), F/G (16K each, offset picks slot pair) */
        uint8_t e = g_io[vcnt + 4], f = g_io[vcnt + 5], g = g_io[vcnt + 6];
        if ((e & 0x87) == 0x84) return g_banks + 0x880000 - 0x800000 + byteoff;
        if ((f & 0x87) == 0x84) { uint32_t o = ((f >> 3) & 3) * 0x4000; if (byteoff >= o && byteoff < o + 0x4000) return g_banks + (0x890000 & 0x7FFFFF) + (byteoff - o); }
        if ((g & 0x87) == 0x84) { uint32_t o = ((g >> 3) & 3) * 0x4000; if (byteoff >= o && byteoff < o + 0x4000) return g_banks + (0x894000 & 0x7FFFFF) + (byteoff - o); }
    } else if (!eng && obj) {                                   /* OBJ ext palette, engine A: F or G with MST 5 */
        uint8_t f = g_io[vcnt + 5], g = g_io[vcnt + 6];
        if ((f & 0x87) == 0x85) return g_banks + (0x890000 & 0x7FFFFF) + (byteoff & 0x3FFF);
        if ((g & 0x87) == 0x85) return g_banks + (0x894000 & 0x7FFFFF) + (byteoff & 0x3FFF);
    } else if (eng && !obj) {                                   /* BG ext palette, engine B: H */
        if ((g_io[0x248] & 0x87) == 0x82) return g_banks + (0x898000 & 0x7FFFFF) + byteoff;
    }
    return NULL;
}
static uint16_t bg_color(int eng, uint32_t dispcnt, int n, uint16_t cnt, int palnum, int idx, int bpp8) {
    if (bpp8 && ((dispcnt >> 30) & 1)) {
        int slot = n; if (n < 2 && (cnt & 0x2000)) slot += 2;
        const uint8_t *p = extpal_ptr(eng, 0, (uint32_t)slot * 0x2000 + (uint32_t)palnum * 0x200 + (uint32_t)idx * 2);
        if (p) return rd16(p);
    }
    return rd16(g_pal + (eng ? 0x400 : 0) + idx * 2);
}

/* mosaic (BGxCNT bit 6, OBJ attribute 0 bit 12): the pixel at (x, y) shows the one at the top left of its mosaic block (MOSAIC: BG h / v, OBJ h / v,
   block size = value + 1). Used by the game at the start of a fight (the background dissolves into blocks). */
static void mosaic_size(uint32_t regb, int obj, int *mx, int *my) { uint16_t m = rd16(g_io + regb + 0x4C); if (obj) m >>= 8; *mx = (m & 15) + 1; *my = ((m >> 4) & 15) + 1; }
static void draw_text_bg(Px *line, int y, int eng, int n, uint16_t cnt, uint32_t dispcnt) {
    uint32_t regb = eng ? 0x1000 : 0;
    int prio = cnt & 3, bpp8 = (cnt >> 7) & 1, size = (cnt >> 14) & 3;
    uint32_t cbase = (((cnt >> 2) & 15) * 0x4000) + (eng ? 0 : ((dispcnt >> 24) & 7) * 0x10000);
    uint32_t sbase = (((cnt >> 8) & 31) * 0x800) + (eng ? 0 : ((dispcnt >> 27) & 7) * 0x10000);
    uint32_t vbase = eng ? 0x06200000u : 0x06000000u;
    int hofs = rd16(g_io + regb + 0x10 + 4 * n) & 0x1FF, vofs = rd16(g_io + regb + 0x12 + 4 * n) & 0x1FF;
    int w = (size & 1) ? 512 : 256, h = (size & 2) ? 512 : 256;
    int mx = 1, my = 1; if ((cnt >> 6) & 1) mosaic_size(regb, 0, &mx, &my);
    int yy = (y - y % my + vofs) & (h - 1);
    static int dn = -2, dy = -1; if (dn == -2) { const char *d = getenv("DBZ_TILEDBG"); if (d) sscanf(d, "%d,%d", &dn, &dy); else dn = -1; }
    const int dbg_line = dn == n && !eng && y == dy; const uint8_t *ext = NULL; int ext_on = bpp8 && ((dispcnt >> 30) & 1);
    int last = -1, tile = 0, flip = 0, palnum = 0, ty = (yy & 255) / 8, tx = 0; uint32_t ta = 0, row = 0; uint16_t e = 0;      /* one map entry serves the 8 pixels of its tile */
    for (int x = 0; x < 256; x++) {
        int xx = ((mx > 1 ? x - x % mx : x) + hofs) & (w - 1), fx = xx & 7;
        if (xx >> 3 != last) {
        last = xx >> 3; uint32_t sb = sbase + ((yy / 256) * ((size & 1) ? 2 : 1) + (xx / 256)) * 0x800;
        tx = (xx & 255) / 8;
        e = rd16(g_vram + (vbase - 0x06000000u) + sb + 2 * (ty * 32 + tx));
        tile = e & 0x3FF; flip = e & 0x400 ? 7 : 0; palnum = e >> 12; int fy = e & 0x800 ? 7 - (yy & 7) : yy & 7;
        ta = (vbase - 0x06000000u) + cbase + tile * (bpp8 ? 64 : 32);
        row = ta + fy * (bpp8 ? 8 : 4);
        if (ext_on) ext = extpal_ptr(eng, 0, (uint32_t)(n + (n < 2 && (cnt & 0x2000) ? 2 : 0)) * 0x2000 + (uint32_t)palnum * 0x200);
        if (!bpp8 && mx == 1 && !dbg_line && !rd32l(g_vram + row)) { x += 7 - fx; continue; }      /* an empty row of a tile */
        }
        int idx; fx ^= flip;
        if (bpp8) idx = g_vram[row + fx]; else { uint8_t b = g_vram[row + fx / 2]; idx = (fx & 1) ? b >> 4 : b & 15; if (idx) idx += palnum * 16; }
        { if (dbg_line && (x & 7) == 0) fprintf(stderr, "[tile] bg%d x%d y%d entry %04X tile %d data @%05X map @%05X\n", n, x, y, e, tile, (unsigned)(ta - (vbase - 0x06000000u)), (unsigned)(sbase + 2 * (ty * 32 + tx))); }
        if (rt_hd_text && !bpp8 && idx) {                                       /* HD text: is this a letter (or label) the game drew into a canvas? */
            uint32_t ni, addr = vbase + (uint32_t)((row - (vbase - 0x06000000u)) + fx / 2); int raw = idx & 15, c = rt_text_vram_pixel(addr, fx & 1, &ni);
            if (c >= 0) { text_canvas[eng][n] = c;
                if (skip_text && rt_text_tagged(c, ni, raw)) {         /* the letter is drawn again at hi-res: here the canvas shows what was there before it (its background), */
                    int u = rt_text_under(c, ni); if (!u) continue;     /* not a hole: a layer below can hold a copy of the same text (the licence screen) that would show through */
                    idx = u + palnum * 16; } }
        }
        if (!idx) continue;
        if (!line[x].set || prio <= line[x].prio) put(&line[x], rgb(ext ? rd16(ext + idx * 2) : rd16(g_pal + (eng ? 0x400 : 0) + idx * 2)), prio, n);
    }
}

static void draw_3d(Px *line, int y, int prio) {
    for (int x = 0; x < 256; x++) {
        uint32_t c = gx_frame[y * 256 + x]; if (!(c >> 24)) continue;
        if (!line[x].set || prio <= line[x].prio) { put(&line[x], c & 0xFFFFFF, prio, 0); if ((c >> 24) != 255) line[x].alpha = (uint8_t)(c >> 27); }
    }
}

static void draw_ext_bg(Px *line, int y, int eng, int n, uint16_t cnt, uint32_t dispcnt) {
    uint32_t regb = eng ? 0x1000 : 0;
    int prio = cnt & 3, size = (cnt >> 14) & 3;
    uint32_t vbase = eng ? 0x06200000u : 0x06000000u;
    uint32_t pr = regb + 0x20 + (n - 2) * 0x10;
    int16_t pa = (int16_t)rd16(g_io + pr), pb_ = (int16_t)rd16(g_io + pr + 2), pc = (int16_t)rd16(g_io + pr + 4), pd = (int16_t)rd16(g_io + pr + 6);
    int32_t x0 = (int32_t)(rd32l(g_io + pr + 8) << 4) >> 4, y0 = (int32_t)(rd32l(g_io + pr + 12) << 4) >> 4;
    int bitmap = (cnt >> 7) & 1, direct = (cnt >> 2) & 1;
    int dim = bitmap ? (size == 0 ? 128 : size == 1 ? 256 : size == 2 ? 512 : 512) : (128 << size);
    int dimy = bitmap ? (size == 0 ? 128 : size == 1 ? 256 : size == 2 ? 256 : 512) : dim;
    uint32_t sbase = ((cnt >> 8) & 31) * (bitmap ? 0x4000 : 0x800), cbase = ((cnt >> 2) & 15) * 0x4000;
    int mx = 1, my = 1; if ((cnt >> 6) & 1) mosaic_size(regb, 0, &mx, &my);
    int ym = y - y % my;
    for (int x = 0; x < 256; x++) {
        int xm = x - x % mx;
        int32_t px = (x0 + pa * xm + pb_ * ym) >> 8, py = (y0 + pc * xm + pd * ym) >> 8;
        if (cnt & 0x2000) { px = ((px % dim) + dim) % dim; py = ((py % dimy) + dimy) % dimy; } else if (px < 0 || py < 0 || px >= dim || py >= dimy) continue;
        uint32_t base = vbase - 0x06000000u;
        uint32_t col; int set = 0;
        if (bitmap) {
            if (direct) { uint16_t c = rd16(g_vram + base + sbase + 2 * (py * dim + px)); if (c & 0x8000) { col = rgb(c); set = 1; } }
            else { int idx = g_vram[base + sbase + py * dim + px]; if (idx) { col = rgb(rd16(g_pal + (eng ? 0x400 : 0) + idx * 2)); set = 1; } }
        } else {
            uint16_t e = rd16(g_vram + base + sbase + 2 * ((py / 8) * (dim / 8) + px / 8));
            int tile = e & 0x3FF, fx = px & 7, fy = py & 7; if (e & 0x400) fx = 7 - fx; if (e & 0x800) fy = 7 - fy;
            int idx = g_vram[base + cbase + tile * 64 + fy * 8 + fx];
            if (idx) { col = rgb(bg_color(eng, dispcnt, n, cnt, e >> 12, idx, 1)); set = 1; if (dbg_on && y == 96 && x == 128) fprintf(stderr, "[render] eng %d bg%d e=%04X idx=%d pal=%d col=%06X extpal=%p\n", eng, n, e, idx, e >> 12, col, (const void *)extpal_ptr(eng, 0, 3 * 0x2000 + (e >> 12) * 0x200 + idx * 2)); }
        }
        if (set && (!line[x].set || prio <= line[x].prio)) put(&line[x], col, prio, n);
    }
}

static void draw_obj(Px *line, int y, int eng, uint32_t dispcnt) {
    static const int sw[4][4] = { {8,16,32,64}, {16,32,32,64}, {8,8,16,32}, {0,0,0,0} }, sh[4][4] = { {8,16,32,64}, {8,8,16,32}, {16,32,32,64}, {0,0,0,0} };
    const uint8_t *oam = g_oam + (eng ? 0x400 : 0);
    uint32_t vbase = eng ? 0x06600000u : 0x06400000u;
    int map1d = (dispcnt >> 4) & 1; int bshift = eng ? ((dispcnt >> 20) & 3) : ((dispcnt >> 20) & 3);
    for (int i = 127; i >= 0; i--) {
        uint16_t a0 = rd16(oam + i * 8), a1 = rd16(oam + i * 8 + 2), a2 = rd16(oam + i * 8 + 4);
        int rs = (a0 >> 8) & 1, dis = (a0 >> 9) & 1, shape = (a0 >> 14) & 3, size = (a1 >> 14) & 3;
        if (!rs && dis) continue;
        if (((a0 >> 10) & 3) == 3) continue;                   /* bitmap objects not supported */
        int w = sw[shape][size], h = sh[shape][size]; if (!w) continue;
        int ox = a1 & 0x1FF; if (ox >= 256) ox -= 512;
        int oy = a0 & 0xFF; int dw = w, dh = h; if (rs && (a0 & 0x200)) { dw *= 2; dh *= 2; }
        int ry = (y - oy) & 0xFF; if (ry >= dh) continue;
        int omos = (a0 >> 12) & 1, omx = 1, omy = 1; if (omos) { mosaic_size(eng ? 0x1000 : 0, 1, &omx, &omy); int ys = y - y % omy, r2 = (ys - oy) & 0xFF; if (r2 < dh) ry = r2; }
        int bpp8 = (a0 >> 13) & 1, tile = a2 & 0x3FF, pal = (a2 >> 12) & 15, prio = (a2 >> 10) & 3;
        int16_t pa = 0x100, pb = 0, pc = 0, pd = 0x100;
        if (rs) { int g = (a1 >> 9) & 31; const uint8_t *p = oam + g * 32; pa = (int16_t)rd16(p + 6); pb = (int16_t)rd16(p + 14); pc = (int16_t)rd16(p + 22); pd = (int16_t)rd16(p + 30); }
        for (int dx = 0; dx < dw; dx++) {
            int sx = ox + dx; if (sx < 0 || sx >= 256) continue;
            int tx, ty;
            int qx = dx; if (omos && omx > 1) { int d2 = sx - sx % omx - ox; if (d2 >= 0) qx = d2; }   /* the column the mosaic block shows */
            if (rs) { int cx = qx - dw / 2, cy = ry - dh / 2; tx = ((pa * cx + pb * cy) >> 8) + w / 2; ty = ((pc * cx + pd * cy) >> 8) + h / 2; if (tx < 0 || ty < 0 || tx >= w || ty >= h) continue; }
            else { tx = qx; ty = ry; if (a1 & 0x1000) tx = w - 1 - tx; if (a1 & 0x2000) ty = h - 1 - ty; }
            int tcol = tx / 8, trow = ty / 8, fx = tx & 7, fy = ty & 7;
            int tn = map1d ? tile * (1 << bshift) + trow * (w / 8) * (bpp8 ? 2 : 1) + tcol * (bpp8 ? 2 : 1) : tile + trow * 32 * (bpp8 ? 1 : 1) + tcol * (bpp8 ? 2 : 1);
            uint32_t ta = (vbase - 0x06000000u) + (uint32_t)tn * 32 + (bpp8 ? fy * 8 + fx : fy * 4 + fx / 2);
            int idx = bpp8 ? g_vram[ta] : ((fx & 1) ? g_vram[ta] >> 4 : g_vram[ta] & 15);
            if (!idx) continue;
            uint16_t c16;
            if (bpp8 && ((dispcnt >> 31) & 1)) { const uint8_t *ep = extpal_ptr(eng, 1, (uint32_t)pal * 0x200 + (uint32_t)idx * 2); c16 = ep ? rd16(ep) : rd16(g_pal + (eng ? 0x600 : 0x200) + idx * 2); }
            else { if (!bpp8) idx += pal * 16; c16 = rd16(g_pal + (eng ? 0x600 : 0x200) + idx * 2); }
            if (!line[sx].set || prio <= line[sx].prio) put(&line[sx], rgb(c16), prio, 4);
            else if (line[sx].layer == 0 && line[sx].alpha < 31) { line[sx].col2 = rgb(c16); line[sx].layer2 = 4; }   /* an object seen through a translucent 3D pixel */
        }
    }
}

/* the pixel indices of one (not rotated, 4 / 8 bit) object, row by row, w x h bytes; returns 0 for objects it cannot read */
static int obj_pixels(int eng, int i, uint32_t dispcnt, uint8_t *pix, int *pw, int *ph) {
    static const int sw[4][4] = { {8,16,32,64}, {16,32,32,64}, {8,8,16,32}, {0,0,0,0} }, sh[4][4] = { {8,16,32,64}, {8,8,16,32}, {16,32,32,64}, {0,0,0,0} };
    const uint8_t *oam = g_oam + (eng ? 0x400 : 0); uint16_t a0 = rd16(oam + i * 8), a1 = rd16(oam + i * 8 + 2), a2 = rd16(oam + i * 8 + 4);
    if (((a0 >> 8) & 3) == 2 || ((a0 >> 10) & 3) == 3) return 0;        /* hidden, bitmap; an affine object gives its unrotated pixels */
    int w = sw[(a0 >> 14) & 3][(a1 >> 14) & 3], h = sh[(a0 >> 14) & 3][(a1 >> 14) & 3]; if (!w) return 0;
    int map1d = (dispcnt >> 4) & 1, bshift = (dispcnt >> 20) & 3, bpp8 = (a0 >> 13) & 1, tile = a2 & 0x3FF;
    uint32_t vbase = (eng ? 0x06600000u : 0x06400000u) - 0x06000000u;
    for (int ty = 0; ty < h; ty++) for (int tx = 0; tx < w; tx++) {
        int tn = map1d ? tile * (1 << bshift) + (ty / 8) * (w / 8) * (bpp8 ? 2 : 1) + (tx / 8) * (bpp8 ? 2 : 1) : tile + (ty / 8) * 32 + (tx / 8) * (bpp8 ? 2 : 1);
        uint32_t ta = vbase + (uint32_t)tn * 32 + (bpp8 ? (ty & 7) * 8 + (tx & 7) : (ty & 7) * 4 + (tx & 7) / 2);
        pix[ty * w + tx] = bpp8 ? g_vram[ta] : (((tx & 7) & 1) ? g_vram[ta] >> 4 : g_vram[ta] & 15);
    }
    *pw = w; *ph = h; return 1;
}
static void oam_log(int eng, uint32_t dispcnt) {                  /* DBZ_OAMLOG=1: the objects shown, with the hash of their pixels and the pixels */
    const uint8_t *oam = g_oam + (eng ? 0x400 : 0); static uint8_t pix[64 * 64];
    for (int i = 0; i < 128; i++) {
        uint16_t a0 = rd16(oam + i * 8), a1 = rd16(oam + i * 8 + 2), a2 = rd16(oam + i * 8 + 4); int w, h;
        if (!obj_pixels(eng, i, dispcnt, pix, &w, &h)) continue;
        uint32_t hsh = 2166136261u; int n = 0; for (int k = 0; k < w * h; k++) { hsh = (hsh ^ pix[k]) * 16777619u; n += pix[k] != 0; }
        if (!n) continue;
        int ox = a1 & 0x1FF; if (ox >= 256) ox -= 512;
        fprintf(stderr, "[oam] f %llu eng %d #%d aff %d x %d y %d %dx%d tile %d pal %d prio %d flip %d%d mode %d hash %08X\n", rt_frame_no, eng, i, (a0 >> 8) & 3, ox, a0 & 0xFF, w, h, a2 & 0x3FF, a2 >> 12, (a2 >> 10) & 3, (a1 >> 12) & 1, (a1 >> 13) & 1, (a0 >> 10) & 3, hsh);
        if (w * h <= 512) for (int y = 0; y < h; y++) { char row[80]; for (int x = 0; x < w; x++) row[x] = "0123456789ABCDEF"[pix[y * w + x] & 15]; row[w] = 0; fprintf(stderr, "[oam]   %s\n", row); }
    }
}

static uint8_t m3d[256 * 192], m3d_nt[256 * 192];                                  /* engine A: 1 where the visible pixel is the 3D layer (for the hi-res composition) */
static uint32_t under[256 * 192], under_nt[256 * 192], *under_out;                 /* ... the colour under it, 0xFF000000 | rgb where a translucent 3D pixel blends with it */
static uint32_t mix3d(uint32_t c, uint32_t below, uint32_t a) {                      /* the DS blend of a translucent 3D pixel (alpha 0..31) */
    uint32_t o = 0; for (int sh = 0; sh < 24; sh += 8) o |= ((((c >> sh) & 255) * (a + 1) + ((below >> sh) & 255) * (31 - a)) / 32) << sh;
    return o;
}
static void render_rows(uint32_t *fb, int eng, int y0, int y1) {
    uint32_t regb = eng ? 0x1000 : 0;
    uint32_t dispcnt = rd32l(g_io + regb);
    int mode = (dispcnt >> 16) & 3;
    for (int y = y0; y < y1; y++) {
        Px line[256]; memset(line, 0, sizeof line);
        uint32_t back = rgb(rd16(g_pal + (eng ? 0x400 : 0)));
        if (mode == 1) {
            for (int pri = 3; pri >= 0; pri--) {
                for (int n = 3; n >= 0; n--) {
                    if (!((dispcnt >> (8 + n)) & 1)) continue;
                    if (!((layer_mask >> n) & 1)) continue;
                    uint16_t cnt = rd16(g_io + regb + 8 + 2 * n);
                    if ((cnt & 3) != pri) continue;
                    int bgmode = dispcnt & 7;
                    if (n == 0 && !eng && (dispcnt & 8)) { draw_3d(line, y, cnt & 3); continue; }       /* 3D layer */
                    int ext = (bgmode == 3 && n == 3) || (bgmode >= 4 && n == 2) || (bgmode == 5 && n == 3) || (bgmode == 1 && n == 2) || (bgmode == 2 && (n == 2 || n == 3)) || (bgmode == 6 && n == 2);
                    if (bgmode == 3 && n == 3 || bgmode == 4 && n == 3 && 0) draw_ext_bg(line, y, eng, n, cnt, dispcnt);
                    else if (ext && (bgmode == 5)) draw_ext_bg(line, y, eng, n, cnt, dispcnt);
                    else draw_text_bg(line, y, eng, n, cnt, dispcnt);
                }
            }
            if (((dispcnt >> 12) & 1) && ((layer_mask >> 4) & 1)) draw_obj(line, y, eng, dispcnt);
        }
        uint32_t bld = rd16(g_io + regb + 0x50), eva = rd16(g_io + regb + 0x52), bly = rd16(g_io + regb + 0x54) & 31, bmode = (bld >> 6) & 3;
        uint32_t evb = (eva >> 8) & 31; eva &= 31; if (eva > 16) eva = 16; if (evb > 16) evb = 16; if (bly > 16) bly = 16;
        const uint32_t mb = rd16(g_io + regb + 0x6C), mf = (mb & 31) > 16 ? 16 : mb & 31, mm = (mb >> 14) & 3;       /* master brightness (screen fades) */
        for (int x = 0; x < 256; x++) {
            uint32_t c = (mode == 0) ? 0xFFFFFF : (line[x].set ? line[x].col : back);
            int see3d = 0;
            if (mode == 1 && (dispcnt & 8) && !eng && line[x].set && line[x].layer == 0) {   /* translucent 3D over a second target blends in every effect mode */
                int l2 = line[x].layer2; uint32_t c2 = l2 == 5 ? back : line[x].col2;
                if ((bld >> (8 + l2)) & 1) { see3d = 1; if (under_out) under_out[y * 256 + x] = 0xFF000000u | c2; if (line[x].alpha < 31) c = mix3d(c, c2, line[x].alpha); }
            }
            if (!eng && under_out && !see3d) under_out[y * 256 + x] = 0;
            if (mode != 0 && bmode && !(see3d && line[x].alpha < 31)) {
                int l1 = line[x].set ? line[x].layer : 5;
                if ((bld >> l1) & 1) {
                    if (bmode == 1) {                              /* alpha blend with the next pixel below if it is a second target */
                        int l2 = line[x].set ? line[x].layer2 : -1; uint32_t c2 = line[x].set ? (line[x].layer2 == 5 ? back : line[x].col2) : 0;
                        if (l2 >= 0 && ((bld >> (8 + l2)) & 1)) {
                            uint32_t o = 0; for (int sh = 0; sh < 24; sh += 8) { uint32_t v = (((c >> sh) & 255) * eva + ((c2 >> sh) & 255) * evb) / 16; if (v > 255) v = 255; o |= v << sh; }
                            c = o;
                        }
                    } else {
                        uint32_t o = 0; for (int sh = 0; sh < 24; sh += 8) { uint32_t v = (c >> sh) & 255; v = bmode == 2 ? v + (255 - v) * bly / 16 : v - v * bly / 16; o |= v << sh; }
                        c = o;
                    }
                }
            }
            if (mm == 1 && mf) { uint32_t o = 0; for (int sh = 0; sh < 24; sh += 8) { uint32_t v = (c >> sh) & 255; v += (255 - v) * mf / 16; o |= v << sh; } c = o; }
            else if (mm == 2 && mf) { uint32_t o = 0; for (int sh = 0; sh < 24; sh += 8) { uint32_t v = (c >> sh) & 255; v -= v * mf / 16; o |= v << sh; } c = o; }
            fb[y * 256 + x] = c;
            if (!eng) m3d_out[y * 256 + x] = mode == 1 && (dispcnt & 8) && line[x].set && line[x].layer == 0 && (layer_mask & 1);
        }
    }
}

/* both engines, in row bands on the thread pool: every row only reads the video state and writes its own pixels */
#define ROW_BANDS 6
static uint32_t *eng_fb[2];
static void rows_job(int i, void *arg) { (void)arg; int e = i / ROW_BANDS, k = i % ROW_BANDS; render_rows(eng_fb[e], e, 192 * k / ROW_BANDS, 192 * (k + 1) / ROW_BANDS); }
static void render_engines(uint32_t *fa, uint32_t *fb) { eng_fb[0] = fa; eng_fb[1] = fb; rt_par_run(rows_job, NULL, 2 * ROW_BANDS); }
/* the hi-res picture of one engine, in row bands */
typedef struct { const uint32_t *L, *un; const uint8_t *m; uint32_t *out; int hs, use3d; } Up;
static void up_job(int k, void *arg) {
    const Up *u = arg; int hs = u->hs, W = 256 * hs;
    for (int y = 192 * k / 16; y < 192 * (k + 1) / 16; y++) for (int x = 0; x < 256; x++) {
        uint32_t Lc = u->L[y * 256 + x], G3 = gx_frame[y * 256 + x], C3 = G3 & 0xFFFFFF, U = u->un[y * 256 + x]; int is3 = u->use3d && u->m[y * 256 + x];
        if (is3 && U && (G3 >> 24) != 255) C3 = mix3d(C3, U, G3 >> 27);
        for (int sy = 0; sy < hs; sy++) {
            uint32_t *o_row = u->out + (size_t)(y * hs + sy) * W + x * hs; const uint32_t *h_row = is3 ? gx_hi + (size_t)(y * hs + sy) * W + x * hs : NULL;
            for (int sx = 0; sx < hs; sx++) {
                uint32_t o = Lc, H = is3 ? h_row[sx] : 0;
                if (is3 && (H >> 24)) {
                    if (U && (H >> 24) != 255) H = 0xFF000000u | mix3d(H & 0xFFFFFF, U, H >> 27);
                    if (Lc == C3) o = H & 0xFFFFFF;
                    else { o = 0; for (int sh = 0; sh < 24; sh += 8) { int h = (H >> sh) & 255, c3 = (C3 >> sh) & 255, l = (Lc >> sh) & 255; int v = c3 > 8 ? h * l / c3 : h + (l - c3); if (v < 0) v = 0; if (v > 255) v = 255; o |= (uint32_t)v << sh; } }
                }
                o_row[sx] = o;
            }
        }
    }
}

/* Renders both engines into XRGB8888 buffers of 256x192; top/bottom follow POWCNT1. */
void rt_render_screens(uint32_t *top, uint32_t *bottom) {
    rt_video_state(&g_io, &g_pal, &g_vram, &g_oam); g_banks = rt_vram_banks();
    if (!env_ready) { env_ready = 1; dbg_on = getenv("DBZ_DBG") != NULL; if (getenv("DBZ_LAYERS")) layer_mask = (uint32_t)strtoul(getenv("DBZ_LAYERS"), 0, 16); }
    static uint32_t a[256 * 192], b[256 * 192], a_nt[256 * 192], b_nt[256 * 192];
    static int oam_dbg, regs_dbg, dbg_asked; if (!dbg_asked) { dbg_asked = 1; oam_dbg = getenv("DBZ_OAMLOG") != NULL; regs_dbg = getenv("DBZ_REGS") != NULL; }
    if (oam_dbg) for (int e = 0; e < 2; e++) oam_log(e, rd32l(g_io + (e ? 0x1000 : 0)));
    rt_text_begin_frame(); for (int e = 0; e < 2; e++) for (int n = 0; n < 4; n++) text_canvas[e][n] = -1;
    skip_text = 0; m3d_out = m3d; under_out = under; render_engines(a, b);
    uint32_t powcnt = rd16(g_io + 0x304);
    if (regs_dbg) { fprintf(stderr, "[regs] powcnt %04X\n", powcnt); for (int e = 0; e < 2; e++) { uint32_t rb = e ? 0x1000 : 0; fprintf(stderr, "[regs] f %llu eng %c dispcnt %08X bgcnt %04X %04X %04X %04X winin %04X winout %04X mosaic %04X bldcnt %04X\n", rt_frame_no, 'A' + e, rd32l(g_io + rb), rd16(g_io + rb + 8), rd16(g_io + rb + 10), rd16(g_io + rb + 12), rd16(g_io + rb + 14), rd16(g_io + rb + 0x48), rd16(g_io + rb + 0x4A), rd16(g_io + rb + 0x4C), rd16(g_io + rb + 0x50)); } }
    memcpy(top, (powcnt & 0x8000) ? a : b, sizeof a); memcpy(bottom, (powcnt & 0x8000) ? b : a, sizeof a);
    /* Enhanced mode: the screens that have something at hi-res again at hs times the size. Engine A's 3D layer comes from gx_hi (corrected by the ratio of the composed colour to the
       DS-resolution 3D colour, which keeps fades and blends); HD text: the pictures without the letters are the base and the letters are drawn on top from a TrueType font. */
    int hd_eng[2] = { 0, 0 }; for (int e = 0; e < 2; e++) for (int n = 0; n < 4; n++) if (rt_hd_text && text_canvas[e][n] >= 0) hd_eng[e] = 1;
    int has3d = gx_scale > 1 && gx_hi, hs = has3d ? gx_scale : (hd_eng[0] || hd_eng[1]) ? 4 : 1;
    rt_hires_has[0] = rt_hires_has[1] = 0; rt_hires_scale = hs;
    if (hs > 1) {
        if (hd_eng[0] || hd_eng[1]) { skip_text = 1; m3d_out = m3d_nt; under_out = under_nt; render_engines(a_nt, b_nt); skip_text = 0; }
        static uint32_t *hb[2]; static int hb_n;
        int W = 256 * hs;
        if (hb_n != hs) { free(hb[0]); free(hb[1]); hb[0] = malloc(4 * (size_t)W * 192 * hs); hb[1] = malloc(4 * (size_t)W * 192 * hs); hb_n = hs; }
        for (int e = 0; e < 2; e++) {
            int scr = (powcnt & 0x8000) ? e : 1 - e, use3d = e == 0 && has3d, usetext = hd_eng[e];
            if (!use3d && !usetext) continue;
            const uint32_t *L = e ? (usetext ? b_nt : b) : (usetext ? a_nt : a); const uint8_t *m = (e == 0 && usetext) ? m3d_nt : m3d; const uint32_t *un = (e == 0 && usetext) ? under_nt : under;
            uint32_t *out = hb[scr];
            Up up = { L, un, m, out, hs, use3d }; rt_par_run(up_job, &up, 16);
            if (usetext) {                                     /* the layers' letters, the lowest layer (highest priority value) first */
                uint32_t regb = e ? 0x1000 : 0;
                for (int pri = 3; pri >= 0; pri--) for (int n = 3; n >= 0; n--) {
                    int c = text_canvas[e][n]; if (c < 0 || (rd16(g_io + regb + 8 + 2 * n) & 3) != pri) continue;
                    int dup = 0; for (int m = 0; m < 4; m++) if (m != n && text_canvas[e][m] == c && m > n) dup = 1; if (dup) continue;
                    rt_text_draw(c, out, hs, e ? b : a, e ? b_nt : a_nt, rd16(g_io + regb + 0x10 + 4 * n) & 0x1FF, rd16(g_io + regb + 0x12 + 4 * n) & 0x1FF);
                } }
            rt_hires_buf[scr] = out; rt_hires_has[scr] = 1;
        }
    }
}

/* test harness: DBZ_RENDERFROM renders every frame like the window does (the HD text bookkeeping runs once per rendered frame) */
void rt_render_discard(void) { static uint32_t top[256 * 192], bot[256 * 192]; rt_render_screens(top, bot); }
void rt_dump_screens(const char *prefix) {
    static uint32_t top[256 * 192], bot[256 * 192];
    rt_render_screens(top, bot);
    char name[600];
    for (int s = 0; s < 2; s++) {
        snprintf(name, sizeof name, "%s_%s.ppm", prefix, s ? "bottom" : "top");
        FILE *f = fopen(name, "wb"); if (!f) continue;
        fprintf(f, "P6\n256 192\n255\n");
        const uint32_t *src = s ? bot : top;
        for (int i = 0; i < 256 * 192; i++) { fputc((src[i] >> 16) & 255, f); fputc((src[i] >> 8) & 255, f); fputc(src[i] & 255, f); }
        fclose(f);
    }
    for (int sc = 0; sc < 2; sc++) if (rt_hires_has[sc]) {            /* Enhanced mode / HD text: also the hi-res picture of that screen */
        int W = 256 * rt_hires_scale, H = 192 * rt_hires_scale; snprintf(name, sizeof name, "%s_hires_%s.ppm", prefix, sc ? "bottom" : "top"); FILE *f = fopen(name, "wb");
        if (f) { fprintf(f, "P6\n%d %d\n255\n", W, H); for (int i = 0; i < W * H; i++) { uint32_t v = rt_hires_buf[sc][i]; fputc((v >> 16) & 255, f); fputc((v >> 8) & 255, f); fputc(v & 255, f); } fclose(f); }
    }
}
