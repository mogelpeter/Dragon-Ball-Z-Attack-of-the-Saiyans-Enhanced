/* Sprites changed from text, see modsprite.h. The file (dCHR version 2): "dCHR", version, number of palettes, u16 number of tiles, palettes of 16
   RGB555 colours, tiles of 32 bytes, then the animations: u16 count, u16 0, u16 place of each (from the first of these words on). An animation is a
   row of frames up to a 0 byte; a frame: number of parts, time, parts of 4 bytes (the front one first), number of marks, marks of 3 bytes, filled up
   to an even length; with bigger numbers: 16, u16 time, number of parts, parts of 6 bytes. GPL-3.0-or-later. */
#include "modsprite.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t rd16(const uint8_t *p) { return p[0] | p[1] << 8; }
static void wr16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static int hexd(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

/* width and height in pixels by shape * 4 + size, as the DS has them */
static const uint8_t SIZES[12][2] = { { 8, 8 }, { 16, 16 }, { 32, 32 }, { 64, 64 }, { 16, 8 }, { 32, 8 }, { 32, 16 }, { 64, 32 }, { 8, 16 }, { 8, 32 }, { 16, 32 }, { 32, 64 } };

#define PICS 32
#define PUTS 1024
typedef struct { char name[32]; int w, h, size; uint32_t tile; uint8_t px[64][64]; } Pic;       /* px: colour number, 0 = see-through */
typedef struct { int pic, x, y, mark, anim, frame, last, palette, behind, line, hit; } Put; /* mark, anim, frame, palette: -1 = none / all; frame to last; hit: 1 = a frame for it was found, 2 = one without room */
/* pic -1: a mark line, mark = its number */
typedef struct { uint8_t *d; size_t n, cap; int bad; } Buf;
static void add(Buf *b, const uint8_t *s, size_t n) {
    if (b->bad) return;
    if (b->n + n > b->cap) { size_t c = (b->n + n) * 2 + 256; uint8_t *d = realloc(b->d, c); if (!d) { b->bad = 1; return; } b->d = d; b->cap = c; }
    memcpy(b->d + b->n, s, n); b->n += n;
}

static int at_frame(const Put *p, int frame) { return p->frame < 0 || (frame >= p->frame && frame <= p->last); }
/* where a picture goes in this frame: the last line for it that fits, or NULL; marks: nm times 3 bytes */
static const Put *put_for(const Put *put, int nput, int pic, int anim, int frame, const uint8_t *marks, int nm, int *x, int *y) {
    for (int i = nput - 1; i >= 0; i--) {
        const Put *p = &put[i]; if (p->pic != pic || (p->anim >= 0 && p->anim != anim) || !at_frame(p, frame)) continue;
        *x = p->x; *y = p->y; if (p->mark < 0) return p;
        for (int k = 0; k < nm; k++) { const uint8_t *m = marks + 3 * k; if ((m[0] & 15) == p->mark) { *x += m[0] & 0x20 ? -m[1] : m[1]; *y += m[0] & 0x80 ? -m[2] : m[2]; return p; } }
    }
    return NULL;
}

/* the animations again, with the pictures in their frames; a = the old ones, n bytes */
static int put_all(const uint8_t *a, size_t n, const Pic *pic, int npic, Put *put, int nput, int npal, int grown, Buf *o, int *parts) {
    if (n < 4) return 0;
    uint32_t count = rd16(a); size_t base = o->n; if (4 + 2 * (size_t)count > n) return 0;
    uint8_t *head = calloc(1, 4 + 2 * (size_t)count); if (!head) return 0;
    wr16(head, count); add(o, head, 4 + 2 * (size_t)count); free(head);
    for (uint32_t i = 0; i < count; i++) {
        size_t p = 4 + (size_t)rd16(a + 4 + 2 * i), at = o->n - base - 4; if (at > 0xFFFF || o->bad) return 0;
        wr16(o->d + base + 4 + 2 * i, (uint32_t)at);
        for (int fr = 0; ; fr++) {
            if (p >= n) return 0;
            uint32_t k = a[p++]; if (!k) break;
            int wide = k == 16, sz = wide ? 6 : 4; uint32_t time; if (p + 4 > n) return 0;
            if (wide) { time = rd16(a + p); k = a[p + 2]; p += 3; } else time = a[p++];
            const uint8_t *old = a + p; p += (size_t)k * sz; if (p >= n) return 0;
            int nm = a[p++]; const uint8_t *marks = a + p; p += 3 * (size_t)nm; if (p > n) return 0; p += p & 1;
            uint8_t ms[255 * 3]; memcpy(ms, marks, 3 * (size_t)nm);          /* the marks first, those of the text instead of or behind the old ones: a picture may hang on them */
            for (int q = 0; q < nput; q++) {
                Put *u = &put[q]; if (u->pic >= 0 || u->anim != (int)i || !at_frame(u, fr)) continue;
                int k2 = 0; while (k2 < nm && (ms[3 * k2] & 15) != u->mark) k2++;
                if (k2 == 255) { u->hit |= 2; continue; } if (k2 == nm) nm++;
                u->hit |= 1;
                ms[3 * k2] = (uint8_t)(u->mark | (u->x < 0) << 5 | (u->y < 0) << 7); ms[3 * k2 + 1] = (uint8_t)abs(u->x); ms[3 * k2 + 2] = (uint8_t)abs(u->y); ++*parts;
            }
            for (int q = 0; q < nput; q++) {
                Put *u = &put[q]; if (u->pic < 0 || (u->anim >= 0 && u->anim != (int)i) || !at_frame(u, fr)) continue;
                int has = u->mark < 0; for (int k2 = 0; k2 < nm && !has; k2++) has = (ms[3 * k2] & 15) == u->mark;
                if (has) u->hit |= 1;
            }
            uint8_t front[PICS * 6], back[PICS * 6]; int nf = 0, nb = 0;
            for (int q = 0; q < npic; q++) {
                int x, y; const Put *u = put_for(put, nput, q, (int)i, fr, ms, nm, &x, &y); if (!u || x < -2048 || x > 2047 || y < -512 || y > 511) continue;
                uint8_t *e = u->behind ? back + 6 * nb++ : front + 6 * nf++; uint32_t s = (uint32_t)pic[q].size;
                wr16(e, ((uint32_t)y & 0x3FF) | (s >> 2) << 14); wr16(e + 2, ((uint32_t)x & 0xFFF) | (s & 3) << 14); wr16(e + 4, pic[q].tile | (u->palette < 0 ? 0 : (uint32_t)(npal - u->palette) << 12)); ++*parts;      /* (the top 4 bits: only in this palette, counted from behind, see rt_hook_piece_drawn) */
            }
            if (k + (uint32_t)(nf + nb) > 127) { nf = nb = 0; for (int q = 0; q < nput; q++) if (put[q].pic >= 0 && (put[q].anim < 0 || put[q].anim == (int)i) && at_frame(&put[q], fr)) put[q].hit |= 2; }      /* no room in this frame */
            if (!wide && !nf && !nb) { uint8_t h[2] = { (uint8_t)k, (uint8_t)time }; add(o, h, 2); add(o, old, k * 4); }
            else {
                uint8_t h[4] = { 16 }; wr16(h + 1, time); h[3] = (uint8_t)(k + (uint32_t)(nf + nb)); add(o, h, 4); add(o, front, (size_t)nf * 6);
                if (wide) for (uint32_t q = 0; q < k; q++) {                 /* pieces of an earlier mod for one palette only: there are more palettes behind it now */
                    uint8_t e[6]; memcpy(e, old + 6 * q, 6); uint32_t v = rd16(e + 4); if (v >> 12 && (v >> 12) + (uint32_t)grown < 16) wr16(e + 4, v + ((uint32_t)grown << 12)); add(o, e, 6);
                }
                else for (uint32_t q = 0; q < k; q++) {                      /* the short form of a part as the long one */
                    const uint8_t *s = old + 4 * q; uint32_t f = s[3]; uint8_t e[6];
                    wr16(e, ((uint32_t)(int8_t)s[1] & 0x3FF) | (f & 2) << 9 | (f >> 2 & 3) << 14); wr16(e + 2, ((uint32_t)(int8_t)s[0] & 0xFFF) | (f >> 4 & 3) << 12 | (f >> 6) << 14); wr16(e + 4, s[2] | (f & 1) << 8); add(o, e, 6);
                }
                add(o, back, (size_t)nb * 6);
            }
            uint8_t m = (uint8_t)nm; add(o, &m, 1); add(o, ms, 3 * (size_t)nm); if ((o->n - base) & 1) add(o, (const uint8_t *)"", 1);
        }
        add(o, (const uint8_t *)"\0", 2);
    }
    return !o->bad;
}

#define CV 512
/* the parts of a frame over each other as the DS shows them: which pixel of the tiles (from tile 0 on) stands at each place, CV / 2 = where the figure stands */
static void paint(const uint8_t *t, size_t npx, const uint8_t *part, uint32_t k, int wide, int32_t *at) {
    int sz = wide ? 6 : 4;
    for (int j = (int)k - 1; j >= 0; j--) {
        const uint8_t *s = part + sz * j; int x, y, fx, fy, size; uint32_t tile;
        if (wide) { uint32_t u = rd16(s), v = rd16(s + 2); y = (int)(u & 0x3FF); if (y > 511) y -= 1024; x = (int)(v & 0xFFF); if (x > 2047) x -= 4096; fx = v >> 12 & 1; fy = v >> 13 & 1; size = (int)((u >> 14) * 4 + (v >> 14)); tile = rd16(s + 4); }
        else { x = (int8_t)s[0]; y = (int8_t)s[1]; tile = s[2] | (s[3] & 1u) << 8; size = (s[3] >> 2 & 3) * 4 + (s[3] >> 6); fx = s[3] >> 4 & 1; fy = s[3] >> 5 & 1; }
        if (size > 11) continue;
        int w = SIZES[size][0], h = SIZES[size][1];
        for (int py = 0; py < h; py++) for (int px = 0; px < w; px++) {
            int X = CV / 2 + x + (fx ? w - 1 - px : px), Y = CV / 2 + y + (fy ? h - 1 - py : py); if (X < 0 || Y < 0 || X >= CV || Y >= CV) continue;
            size_t o = ((size_t)tile + (size_t)(py / 8 * (w / 8) + px / 8)) * 64 + (size_t)(py % 8 * 8 + px % 8);
            if (o < npx && (t[o >> 1] >> (o & 1 ? 4 : 0) & 15)) at[Y * CV + X] = (int32_t)o;
        }
    }
}
/* animations = 0 4 5 ...: the animations again in this order (also twice, or left out). Tiles no frame shows any more are left out too.
   d: the file, n bytes, with version 2; a new one or NULL */
static uint8_t *reorder(const uint8_t *d, size_t n, const int *list, int nl, size_t *out) {
    size_t np = d[5], nt = rd16(d + 6), tiles = 8 + 32 * np, at = tiles + 32 * nt; const uint8_t *a = d + at; size_t an = n - at; if (an < 4) return NULL;
    uint32_t count = rd16(a); uint16_t *map = calloc(nt + 1, 2); Buf b = { 0 }; if (!map || 4 + 2 * (size_t)count > an) { free(map); return NULL; }
    for (int pass = 0; pass < 2; pass++) {                                   /* first which tiles are needed, then writing */
        size_t base = 0;
        if (pass) {
            size_t k = 0; add(&b, d, tiles); for (size_t t = 0; t < nt; t++) if (map[t]) { add(&b, d + tiles + 32 * t, 32); map[t] = (uint16_t)k++; }
            if (b.bad) break;
            wr16(b.d + 6, (uint32_t)k); base = b.n; uint8_t h[4 + 2 * 64] = { 0 }; wr16(h, (uint32_t)nl); add(&b, h, 4 + 2 * (size_t)nl);
        }
        for (int i = 0; i < nl; i++) {
            if ((uint32_t)list[i] >= count) goto bad;
            size_t p = 4 + (size_t)rd16(a + 4 + 2 * list[i]), from = p, to = b.n; if (from & 1) goto bad;      /* (frames start at even places: the copy is walked through the same way) */
            if (pass) { if (b.bad || to - base - 4 > 0xFFFF) goto bad; wr16(b.d + base + 4 + 2 * (size_t)i, (uint32_t)(to - base - 4)); }
            for (int all = 0; ; all = 1) {                                   /* the length of it, its tiles */
                if (p >= an) goto bad;
                uint32_t k = a[p++]; if (!k) { (void)all; break; }
                int wide = k == 16; if (p + 4 > an) goto bad; if (wide) { k = a[p + 2]; p += 3; } else p++;
                size_t part = p, sz = wide ? 6 : 4; p += k * sz; if (p >= an) goto bad; p += 1 + 3 * (size_t)a[p]; if (p > an) goto bad; p += p & 1;
                if (!pass) for (uint32_t q = 0; q < k; q++) {
                    const uint8_t *s = a + part + sz * q; int size = wide ? (int)((rd16(s) >> 14) * 4 + (rd16(s + 2) >> 14)) : (s[3] >> 2 & 3) * 4 + (s[3] >> 6); uint32_t t = wide ? rd16(s + 4) & 0xFFF : s[2] | (s[3] & 1u) << 8;
                    if (size > 11) goto bad;
                    for (int z = SIZES[size][0] * SIZES[size][1] / 64; z > 0; z--, t++) if (t < nt) map[t] = 1;
                }
            }
            if (!pass) continue;
            add(&b, a + from, p - from); add(&b, (const uint8_t *)"", 1); if ((b.n - base) & 1) add(&b, (const uint8_t *)"", 1);
            if (b.bad) goto bad;
            for (size_t q = to; q + 4 < b.n && b.d[q]; ) {                                  /* the numbers of the tiles that are left */
                uint32_t k = b.d[q]; int wide = k == 16; size_t sz = wide ? 6 : 4; if (wide) k = b.d[q + 3]; q += wide ? 4 : 2;
                if (q + k * sz >= b.n) goto bad;
                for (; k; k--, q += sz) {
                    uint8_t *s = b.d + q; uint32_t t = wide ? rd16(s + 4) & 0xFFF : s[2] | (s[3] & 1u) << 8, v = t < nt ? map[t] : 0;
                    if (wide) wr16(s + 4, v | (rd16(s + 4) & 0xF000)); else { s[2] = (uint8_t)v; s[3] = (uint8_t)((s[3] & 0xFE) | v >> 8); }
                }
                q += 1 + 3 * (size_t)b.d[q]; q += (q - base) & 1;
            }
        }
    }
    free(map); if (b.bad) { free(b.d); return NULL; }
    *out = b.n; return b.d;
bad:
    free(map); free(b.d); return NULL;
}

/* The place of a mark in a frame, from CV / 2: one of the text's own "mark" lines or the sprite's. 0 = it has none */
static int mark_at(const Put *put, int nput, int mark, int anim, int frame, const uint8_t *mk, int nm, int *x, int *y) {
    *x = *y = CV / 2;
    for (int i = nput - 1; i >= 0; i--) if (put[i].pic < 0 && put[i].mark == mark && put[i].anim == anim && at_frame(&put[i], frame)) { *x += put[i].x; *y += put[i].y; return 1; }
    for (int m = 0; m < nm; m++) if ((mk[3 * m] & 15) == mark) { *x += mk[3 * m] & 0x20 ? -mk[3 * m + 1] : mk[3 * m + 1]; *y += mk[3 * m] & 0x80 ? -mk[3 * m + 2] : mk[3 * m + 2]; return 1; }
    return 0;
}

/* cut <light> <dark> [mark <n>] [reach <n>]: takes hair of these two colours away: where they fill 3 x 3 pixels, and its edge, but not the outline of
   what lies beside it. Then recolour. recolour <colours> = <colours> [mark <n>] [box <x1> <y1> <x2> <y2>] [spots <percent>] [stripes <height>] [solid] [animation <n>] [frame <n>]: other colour numbers for the pixels of a figure, as it
   stands in its frames; a box counts from the mark named, otherwise from mark 1 (the head) or, in frames without it, from where the figure stands; the last line that fits a pixel counts;
   solid: only the inside of a patch of these colours, not its edge */
typedef struct { uint8_t from[16], to[16]; int box, x1, y1, x2, y2, spots, stripes, solid, mark, anim, frame, last, line, hit; } Recol;
typedef struct { int light, dark, mark, reach, line; } Cut;
#define RECOLS 64
static int spot(int x, int y) {                                              /* 0 to 99: blots about three pixels wide, always the same ones */
    int best = 99, cx = (x + 4096) / 4, cy = (y + 4096) / 4;
    for (int j = -1; j < 2; j++) for (int i = -1; i < 2; i++) {
        uint32_t h = (uint32_t)(cx + i) * 73856093u ^ (uint32_t)(cy + j) * 19349663u; h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
        int px = (cx + i) * 4 - 4096 + (int)(h & 3), py = (cy + j) * 4 - 4096 + (int)(h >> 2 & 3), dx = x - px, dy = y - py, v = dx * dx + dy * dy <= 1 ? (int)(h >> 8) % 100 : 99; if (v < best) best = v;
    }
    return best;
}
static int recolour(uint8_t *t, size_t nt, const uint8_t *a, size_t n, Recol *r, int nr, const Cut *cut, const Put *put, int nput) {
    size_t npx = nt * 64; uint8_t *to = malloc(npx + 1), *hair = malloc(CV * CV); int32_t *at = malloc(CV * CV * sizeof *at); int ok = 0; if (!to || !at || !hair || n < 4) goto end;
    memset(to, 255, npx + 1); uint32_t count = rd16(a); if (4 + 2 * (size_t)count > n) goto end;
    for (uint32_t i = 0; i < count; i++) { size_t p = 4 + (size_t)rd16(a + 4 + 2 * i); for (int fr = 0; ; fr++) {
        if (p >= n) goto end;
        uint32_t k = a[p++]; if (!k) break;
        int wide = k == 16; if (p + 4 > n) goto end;
        if (wide) { k = a[p + 2]; p += 3; } else p++;
        const uint8_t *part = a + p; int sz = wide ? 6 : 4; p += (size_t)k * sz; if (p >= n) goto end;
        int nm = a[p++]; const uint8_t *mk = a + p; p += 3 * (size_t)nm; if (p > n) goto end; p += p & 1;
        int mx[16], my[16], has[16]; for (int q = 0; q < 16; q++) has[q] = mark_at(put, nput, q, (int)i, fr, mk, nm, &mx[q], &my[q]);
        memset(at, 255, CV * CV * sizeof *at); paint(t, npx, part, k, wide, at);
#define COLOUR(c) (at[c] < 0 ? 0 : t[at[c] >> 1] >> (at[c] & 1 ? 4 : 0) & 15)
        if (cut->line && has[cut->mark]) {
            int x0 = mx[cut->mark] - cut->reach, x1 = mx[cut->mark] + cut->reach, y0 = my[cut->mark] - cut->reach, y1 = my[cut->mark] + cut->reach;
            if (x0 < 3) x0 = 3; if (y0 < 3) y0 = 3; if (x1 > CV - 4) x1 = CV - 4; if (y1 > CV - 4) y1 = CV - 4;
            memset(hair, 0, CV * CV);
            for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
                int all = 1; for (int d = 0; d < 9 && all; d++) { int v = COLOUR((y + d / 3 - 1) * CV + x + d % 3 - 1); all = v == cut->light || v == cut->dark; }
                if (all) for (int d = 0; d < 9; d++) hair[(y + d / 3 - 1) * CV + x + d % 3 - 1] |= 1;
            }
            for (int pass = 0; pass < 3; pass++) {      /* the thin ends, a pixel further each time */
              for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
                int c = y * CV + x, v = COLOUR(c), near_ = 0; if (hair[c] & 1 || (v != cut->light && v != cut->dark)) continue;
                for (int d = 0; d < 9 && !near_; d++) near_ = hair[c + (d / 3 - 1) * CV + d % 3 - 1] & 1;
                if (near_) hair[c] |= 2;
              }
              for (int q = 0; q < CV * CV; q++) if (hair[q] & 2) hair[q] = 1;
            }
            for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
                int c = y * CV + x, edge = 0; if (!(hair[c] & 1) || to[at[c]] != 255) continue;
                if (COLOUR(c) == cut->dark) for (int d = 0; d < 9 && !edge; d++) { int v = COLOUR(c + (d / 3 - 1) * CV + d % 3 - 1); edge = v && v != cut->light && v != cut->dark; }
                if (!edge) to[at[c]] = 0, hair[c] = 4;
            }
            for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {      /* crumbs: what is left of these two colours with nothing of the figure near it */
                int c = y * CV + x, v = COLOUR(c), near_ = 0; if ((v != cut->light && v != cut->dark) || hair[c] & 4) continue;
                for (int d = 0; d < 25 && !near_; d++) { int w = COLOUR(c + (d / 5 - 2) * CV + d % 5 - 2); near_ = w && w != cut->light && w != cut->dark; }
                if (!near_ && to[at[c]] == 255) to[at[c]] = 0;
            }
        }
        for (int c = 0; c < CV * CV; c++) {
            int32_t o = at[c]; if (o < 0) continue;
            int v = COLOUR(c);
            for (int q = nr - 1; q >= 0; q--) {
                Recol *u = &r[q]; if (u->from[v] == 0 || (u->anim >= 0 && (u->anim != (int)i || (u->frame >= 0 && (fr < u->frame || fr > u->last))))) continue;
                int mk1 = u->mark < 0 ? 1 : u->mark, x = c % CV - mx[mk1], y = c / CV - my[mk1]; if (u->box && ((u->mark >= 0 && !has[mk1]) || x < u->x1 || x > u->x2 || y < u->y1 || y > u->y2)) continue;
                if (u->solid) { int cx = c % CV, cy = c / CV; if (cx < 1 || cy < 1 || cx > CV - 2 || cy > CV - 2 || !u->from[COLOUR(c - 1)] || !u->from[COLOUR(c + 1)] || !u->from[COLOUR(c - CV)] || !u->from[COLOUR(c + CV)]) continue; }
                if ((u->spots && spot(x, y) >= u->spots) || (u->stripes && ((y + 4096) / u->stripes & 1))) continue;
                u->hit = 1; if (to[o] == 255) to[o] = u->to[v]; break;
            }
        }
    } }
    for (size_t o = 0; o < npx; o++) if (to[o] != 255) { int sh = o & 1 ? 4 : 0; t[o >> 1] = (uint8_t)((t[o >> 1] & (sh ? 15 : 0xF0)) | to[o] << sh); }
    ok = 1; for (size_t q = 0; q < npx && ok == 1; q++) if (to[q] != 255) ok = 2;
end:
    free(to); free(at); free(hair); return ok;
}

/* hair <light> <dark> = <new> <instead>: the hair shares its dark colour with the outlines of the whole figure. This gives it a number of its own:
   where the two colours fill at least 3 x 3 pixels near the head (mark 1), dark becomes new; the outermost pixels stay the outline. What had the
   number new before gets instead, what had light elsewhere gets dark. t: the tiles, nt of them; a: the animations, n bytes */
typedef struct { int light, dark, neu, instead, line; } Hair;
static int hair_split(uint8_t *t, size_t nt, const uint8_t *a, size_t n, const Hair *q) {
    size_t npx = nt * 64; uint8_t *is = calloc(1, npx + 1), *in = malloc(CV * CV), *core = malloc(CV * CV); int32_t *at = malloc(CV * CV * sizeof *at); int found = 0, ok = 0;
    if (!is || !in || !core || !at || n < 4) goto end;
    uint32_t count = rd16(a); if (4 + 2 * (size_t)count > n) goto end;
    for (uint32_t i = 0; i < count; i++) for (size_t p = 4 + (size_t)rd16(a + 4 + 2 * i); ; ) {
        if (p >= n) goto end;
        uint32_t k = a[p++]; if (!k) break;
        int wide = k == 16; if (p + 4 > n) goto end;
        if (wide) { k = a[p + 2]; p += 3; } else p++;
        const uint8_t *part = a + p; int sz = wide ? 6 : 4; p += (size_t)k * sz; if (p >= n) goto end;
        int nm = a[p++]; const uint8_t *mk = a + p; p += 3 * (size_t)nm; if (p > n) goto end; p += p & 1;
        int m = 0; while (m < nm && (mk[3 * m] & 15) != 1) m++;
        if (m == nm) continue;
        int hx = CV / 2 + (mk[3 * m] & 0x20 ? -mk[3 * m + 1] : mk[3 * m + 1]), hy = CV / 2 + (mk[3 * m] & 0x80 ? -mk[3 * m + 2] : mk[3 * m + 2]);
        memset(in, 0, CV * CV); memset(core, 0, CV * CV); memset(at, 255, CV * CV * sizeof *at); paint(t, npx, part, k, wide, at);      /* in: 1 = a pixel of the figure, 3 = one of the two colours */
        for (int c = 0; c < CV * CV; c++) if (at[c] >= 0) { int v = t[at[c] >> 1] >> (at[c] & 1 ? 4 : 0) & 15; in[c] = v == q->light || v == q->dark ? 3 : 1; }
#define REACH 26                                                            /* how far from the head's mark hair can be */
        int x0 = hx - REACH < 1 ? 1 : hx - REACH, x1 = hx + REACH > CV - 4 ? CV - 4 : hx + REACH, y0 = hy - 6 < 1 ? 1 : hy - 6, y1 = hy + REACH + 10 > CV - 4 ? CV - 4 : hy + REACH + 10;
        for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
            int all = 1; for (int d = 0; d < 9 && all; d++) all = in[(y + d / 3) * CV + x + d % 3] == 3;
            if (all) for (int d = 0; d < 9; d++) if (x + d % 3 <= x1 && y + d / 3 <= y1) core[(y + d / 3) * CV + x + d % 3] = 1;
        }
        for (int y = y0 - 1; y <= y1 + 1; y++) for (int x = x0 - 1; x <= x1 + 1; x++) {      /* and the pixels beside it: the thin ends */
            int c = y * CV + x, near_ = 0; if (in[c] != 3 || y < 1 || x < 1) continue;
            for (int d = 0; d < 9 && !near_; d++) near_ = core[c + (d / 3 - 1) * CV + d % 3 - 1];
            if (near_ && in[c - 1] && in[c + 1] && in[c - CV] && in[c + CV]) is[at[c]] = 1, found++;
        }
    }
    for (size_t o = 0; o < npx; o++) {
        int sh = o & 1 ? 4 : 0, v = t[o >> 1] >> sh & 15, w = v == q->neu ? q->instead : is[o] ? (v == q->dark ? q->neu : v) : v == q->light ? q->dark : v;
        t[o >> 1] = (uint8_t)((t[o >> 1] & (sh ? 15 : 0xF0)) | w << sh);
    }
    ok = found > 0;
end:
    free(is); free(in); free(core); free(at); return ok;
}

#define FAIL(...) do { int k_ = snprintf(err, errn, "line %d: ", line); if (k_ > 0 && (size_t)k_ < errn) snprintf(err + k_, errn - (size_t)k_, __VA_ARGS__); goto fail; } while (0)

uint8_t *sp_apply(const uint8_t *cur, size_t n, const char *text, int line, size_t *out_n, int *parts, char *err, size_t errn) {
    Buf o = { 0 }; Pic *pic = calloc(PICS, sizeof *pic); Put *put = calloc(PUTS, sizeof *put); Recol *rec = calloc(RECOLS, sizeof *rec); uint8_t *own = NULL; int order[64], norder = 0, nrec = 0, first = 1; Cut cut = { 0 };
    int npic = 0, nput = 0; Pic *open = NULL; Hair hair = { 0 };
    *parts = 0; snprintf(err, errn, "not enough memory"); if (!pic || !put || !rec) goto fail;
    size_t np = n >= 8 ? cur[5] : 0, nt = n >= 8 ? rd16(cur + 6) : 0, tiles = 8 + 32 * np, anims = tiles + 32 * nt;
    if (n < 8 || memcmp(cur, "dCHR", 4) || !np || np > 16 || anims > n) { snprintf(err, errn, "this file is not a sprite"); goto fail; }
    add(&o, cur, tiles); if (o.bad) goto fail;
    for (const char *p = text; *p; line++) {
        size_t len = strcspn(p, "\n"); char l[200], w[40][32]; int nw = 0;
        if (len >= sizeof l) FAIL("too long");
        memcpy(l, p, len); l[len] = 0; p += len + (p[len] == '\n');
        char *h = strchr(l, '#'); if (h) *h = 0;
        for (char *t = l; ; nw++) { t += strspn(t, " \t\r"); size_t k = strcspn(t, " \t\r"); if (!k) break; if (nw == 40) FAIL("too many words"); if (k > 31 && nw) FAIL("%.40s: too long", t); if (nw || k < 32) snprintf(w[nw], 32, "%.*s", (int)k, t); else w[nw][0] = 0; t += k; }
        if (!nw) continue;
        int indented = l[0] == ' ' || l[0] == '\t';
        if (open && indented) {                                              /* a row of a picture: one letter per pixel */
            char *t = l + strspn(l, " \t"); int k = 0; if (nw > 1) FAIL("a row of a picture has no spaces"); if (open->h == 64) FAIL("a picture has at most 64 rows");
            for (; *t && !strchr(" \t\r", *t); t++, k++) { int c = *t == '.' ? 0 : hexd(*t); if (c < 0 || k == 64) FAIL("a row of a picture: up to 64 letters 1-9, A-F (colours) or . (see-through)"); open->px[open->h][k] = (uint8_t)c; }
            if (k > open->w) open->w = k; open->h++; continue;
        }
        open = NULL; char *z; int front = first; first = 0;
        if (!strcmp(w[0], "animations") && nw > 2 && !strcmp(w[1], "=")) {       /* animations = <number> ...: this order, before all others */
            if (!front) FAIL("animations must be the first line"); if (cur[4] != 2) FAIL("the animations of this sprite cannot be read");
            for (int i = 2; i < nw; i++) { long v = strtol(w[i], &z, 10); if (*z || v < 0 || v > 9999) FAIL("animations: %s is not a number", w[i]); order[norder++] = (int)v; }
            if (!(own = reorder(cur, n, order, norder, &n))) FAIL("animations: one of them is not there, or the sprite cannot be read");
            cur = own; nt = rd16(cur + 6); anims = tiles + 32 * nt; o.n = 0; add(&o, cur, tiles); if (o.bad) goto fail; ++*parts;
        } else if ((!strcmp(w[0], "recolour") || !strcmp(w[0], "recolor")) && nw > 3) {      /* recolour <colours> = <colours> [box x1 y1 x2 y2] [spots n] [animation n] [frame n or n-m] */
            Recol u = { .mark = -1, .anim = -1, .frame = -1, .line = line }; int eq = 1, i; while (eq < nw && strcmp(w[eq], "=")) eq++;
            if (cur[4] != 2) FAIL("the animations of this sprite cannot be read"); if (nrec == RECOLS) FAIL("more than %d recolour lines", RECOLS);
            if (eq == nw || eq == 1) FAIL("recolour <colours> = <as many colours> expected");
            for (i = 1; i < eq; i++) { long f = strtol(w[i], &z, 10); if (*z || f < 1 || f > 15) FAIL("recolour: %s is not a colour number 1 to 15", w[i]); if (eq + i >= nw) FAIL("recolour: as many colours behind the = as before it"); long v = strtol(w[eq + i], &z, 10); if (*z || v < 0 || v > 15) FAIL("recolour: %s is not a colour number 0 (see-through) to 15", w[eq + i]); u.from[f] = 1; u.to[f] = (uint8_t)v; }
            for (i = 2 * eq; i < nw; i++) {
                if (!strcmp(w[i], "box") && i + 4 < nw) { int *v[4] = { &u.x1, &u.y1, &u.x2, &u.y2 }; for (int k = 0; k < 4; k++) { *v[k] = (int)strtol(w[++i], &z, 10); if (*z) FAIL("%s is not a number", w[i]); } u.box = 1; continue; }
                if (!strcmp(w[i], "solid")) { u.solid = 1; continue; }
                int *t = !strcmp(w[i], "spots") ? &u.spots : !strcmp(w[i], "stripes") ? &u.stripes : !strcmp(w[i], "mark") ? &u.mark : !strcmp(w[i], "animation") ? &u.anim : !strcmp(w[i], "frame") ? &u.frame : NULL;
                if (!t || i + 1 == nw) FAIL("solid, box (four numbers), mark, spots, stripes, animation or frame (each with a number) expected, not %s", w[i]);
                long v = strtol(w[++i], &z, 10), v2 = v; if (t == &u.frame && *z == '-' && z != w[i]) v2 = strtol(z + 1, &z, 10); if (*z || v < 0 || v > 9999 || v2 < v || v2 > 9999 || ((t == &u.spots || t == &u.stripes) && (v < 1 || v > 99)) || (t == &u.mark && v > 15)) FAIL("%s is not a number that fits here", w[i]); *t = (int)v; if (t == &u.frame) u.last = (int)v2;
            }
            if (u.frame >= 0 && u.anim < 0) FAIL("frame only together with animation"); rec[nrec++] = u; ++*parts;
        } else
        if (!strcmp(w[0], "cut") && nw >= 3) {                                /* cut <light> <dark> [mark n] [reach n] */
            long a = strtol(w[1], &z, 10), b = *z ? 0 : strtol(w[2], &z, 10); Cut u = { (int)a, (int)b, 1, 26, line };
            if (*z || a < 1 || a > 15 || b < 1 || b > 15 || a == b) FAIL("cut: two colour numbers 1 to 15 expected"); if (cut.line) FAIL("cut stands there already"); if (cur[4] != 2) FAIL("the animations of this sprite cannot be read");
            for (int i = 3; i < nw; i++) { int *t = !strcmp(w[i], "mark") ? &u.mark : !strcmp(w[i], "reach") ? &u.reach : NULL; if (!t || i + 1 == nw) FAIL("mark or reach (each with a number) expected, not %s", w[i]); long v = strtol(w[++i], &z, 10); if (*z || v < 0 || v > (t == &u.mark ? 15 : 200)) FAIL("%s is not a number that fits here", w[i]); *t = (int)v; }
            cut = u; ++*parts;
        } else if ((!strcmp(w[0], "colour") || !strcmp(w[0], "color")) && nw == 4 && !strcmp(w[2], "=")) {      /* colour [palette:]number = RRGGBB */
            long a = 0, c = strtol(w[1], &z, 10); if (*z == ':') { a = c; c = strtol(z + 1, &z, 10); }
            if (*z || a < 0 || a >= (long)np || c < 1 || c > 15) FAIL("colour %s: the number is 1 to 15%s", w[1], np > 1 ? ", or palette:number" : "");
            int v[6], ok = strlen(w[3]) == 6; for (int i = 0; ok && i < 6; i++) ok = (v[i] = hexd(w[3][i])) >= 0;
            if (!ok) FAIL("%s: a colour is written as RRGGBB", w[3]);
            uint32_t r = (uint32_t)(v[0] * 16 + v[1]), g = (uint32_t)(v[2] * 16 + v[3]), b = (uint32_t)(v[4] * 16 + v[5]);
            wr16(o.d + 8 + 32 * a + 2 * c, (r * 31 + 127) / 255 | ((g * 31 + 127) / 255) << 5 | ((b * 31 + 127) / 255) << 10); ++*parts;
        } else if (!strcmp(w[0], "palette") && nw == 4 && !strcmp(w[2], "=")) {   /* palette <new> = <old>: one more, a copy */
            long a = strtol(w[1], &z, 10), b = *z ? -1 : strtol(w[3], &z, 10);
            if (*z || b < 0 || b >= (long)np) FAIL("palette %s: there is no palette %s", w[1], w[3]);
            if (a != (long)np || np == 16) FAIL("palette %s: the next new one is %d%s", w[1], (int)np, np == 16 ? ", more than 16 are not possible" : "");
            uint8_t row[32]; memcpy(row, o.d + 8 + 32 * b, 32); add(&o, row, 32); if (o.bad) goto fail; o.d[5] = (uint8_t)++np; ++*parts;
        } else if (!strcmp(w[0], "hair") && nw == 6 && !strcmp(w[3], "=")) {      /* hair <light> <dark> = <new> <instead> */
            long v[4]; const int at[4] = { 1, 2, 4, 5 }; for (int i = 0; i < 4; i++) { v[i] = strtol(w[at[i]], &z, 10); if (*z || v[i] < 1 || v[i] > 15) FAIL("hair: %s is not a colour number 1 to 15", w[at[i]]); for (int j = 0; j < i; j++) if (v[i] == v[j]) FAIL("hair: four different colours expected"); }
            if (hair.line) FAIL("hair stands there already"); if (cur[4] != 2) FAIL("the animations of this sprite cannot be read");
            hair = (Hair){ (int)v[0], (int)v[1], (int)v[2], (int)v[3], line };
            for (size_t i = 0; i < np; i++) memcpy(o.d + 8 + 32 * i + 2 * v[2], o.d + 8 + 32 * i + 2 * v[1], 2);      /* looks as before in the palettes there are */
            ++*parts;
        } else if (!strcmp(w[0], "picture") && nw == 2) {
            for (int i = 0; i < npic; i++) if (!strcmp(pic[i].name, w[1])) FAIL("there is a picture %s already", w[1]);
            if (npic == PICS) FAIL("more than %d pictures", PICS);
            open = &pic[npic++]; snprintf(open->name, sizeof open->name, "%s", w[1]);
        } else if (!strcmp(w[0], "put") && nw >= 5 && !strcmp(w[2], "at")) {  /* put <picture> at <x> <y> [mark n] [animation n] [frame n or n-m] [palette n] [behind] */
            Put u = { -1, 0, 0, -1, -1, -1, -1, -1, 0, line, 0 }; for (int i = 0; i < npic; i++) if (!strcmp(pic[i].name, w[1])) u.pic = i;
            if (u.pic < 0) FAIL("there is no picture %s above", w[1]);
            u.x = (int)strtol(w[3], &z, 10); if (*z || u.x < -300 || u.x > 300) FAIL("%s is not a place", w[3]);
            u.y = (int)strtol(w[4], &z, 10); if (*z || u.y < -300 || u.y > 300) FAIL("%s is not a place", w[4]);
            for (int i = 5; i < nw; i++) {
                if (!strcmp(w[i], "behind")) { u.behind = 1; continue; }
                int *t = !strcmp(w[i], "mark") ? &u.mark : !strcmp(w[i], "animation") ? &u.anim : !strcmp(w[i], "frame") ? &u.frame : !strcmp(w[i], "palette") ? &u.palette : NULL;
                if (!t || i + 1 == nw) FAIL("mark, animation, frame, palette (each with a number) or behind expected, not %s", w[i]);
                long v = strtol(w[++i], &z, 10), v2 = v; if (t == &u.frame && *z == '-' && z != w[i]) v2 = strtol(z + 1, &z, 10); if (*z || v2 < v || v2 > 9999 || v < 0 || v > 9999) FAIL("%s is not a number", w[i]); if (t == &u.mark && v > 15) FAIL("a mark has a number 0 to 15"); if (t == &u.palette && v >= (long)np) FAIL("palette %ld: the sprite has none (a line palette %ld = 0 above makes it)", v, v); *t = (int)v; if (t == &u.frame) u.last = (int)v2;
            }
            if (nput == PUTS) FAIL("more than %d put and mark lines", PUTS);
            put[nput++] = u;
        } else if (!strcmp(w[0], "mark") && (nw == 7 || nw == 9) && !strcmp(w[2], "at") && !strcmp(w[5], "animation") && (nw == 7 || !strcmp(w[7], "frame"))) {      /* mark <n> at <x> <y> animation <n> [frame <n> or <n>-<m>] */
            long v[5] = { 0, 0, 0, 0, -1 }, last = -1; const int at[5] = { 1, 3, 4, 6, 8 };
            for (int i = 0; i < 5 && at[i] < nw; i++) { v[i] = last = strtol(w[at[i]], &z, 10); if (i == 4 && *z == '-' && z != w[8]) last = strtol(z + 1, &z, 10); if (*z || !w[at[i]][0] || last < v[i]) FAIL("%s is not a number", w[at[i]]); }
            if (v[0] < 0 || v[0] > 15 || labs(v[1]) > 255 || labs(v[2]) > 255 || v[3] < 0 || v[3] > 9999 || v[4] < -1 || last > 9999) FAIL("a mark has a number 0 to 15 and a place within 255");
            if (nput == PUTS) FAIL("more than %d put and mark lines", PUTS);
            put[nput++] = (Put){ -1, (int)v[1], (int)v[2], (int)v[0], (int)v[3], (int)v[4], (int)last, -1, 0, line, 0 };
        } else FAIL("colour <number> = RRGGBB, recolour <colours> = <colours>, animations = <numbers>, palette <new> = <old>, hair <light> <dark> = <new> <instead>, picture <name>, put <picture> at <x> <y> or mark <n> at <x> <y> animation <n> expected");
    }
    add(&o, cur + tiles, anims - tiles); if (o.bad) { snprintf(err, errn, "not enough memory"); goto fail; }
    if (hair.line && !hair_split(o.d + 8 + 32 * np, nt, cur + anims, n - anims, &hair)) { snprintf(err, errn, "line %d: no hair was found", hair.line); goto fail; }
    const Cut none = { 0 }; int did = 2;
    for (int i = 0; cut.line && did == 2 && i < 8; i++) { did = recolour(o.d + 8 + 32 * np, nt, cur + anims, n - anims, rec, 0, &cut, put, nput); if (!i && did == 1) { snprintf(err, errn, "line %d: no hair was found", cut.line); goto fail; } }      /* (what lay under the hair shows now) */
    if (!did || (nrec && !recolour(o.d + 8 + 32 * np, nt, cur + anims, n - anims, rec, nrec, &none, put, nput))) { snprintf(err, errn, "the animations of this sprite cannot be read"); goto fail; }
    for (int i = 0; i < npic; i++) {                                         /* the pictures' tiles behind the old ones, in the smallest size of the DS */
        Pic *q = &pic[i]; int best = -1; for (int s = 0; s < 12; s++) if (SIZES[s][0] >= q->w && SIZES[s][1] >= q->h && (best < 0 || SIZES[s][0] * SIZES[s][1] < SIZES[best][0] * SIZES[best][1])) best = s;
        if (!q->h) { snprintf(err, errn, "the picture %s has no rows", q->name); goto fail; }
        q->size = best; q->tile = (uint32_t)nt;
        for (int ty = 0; ty < SIZES[best][1]; ty += 8) for (int tx = 0; tx < SIZES[best][0]; tx += 8, nt++) { uint8_t t[32]; for (int k = 0; k < 32; k++) t[k] = (uint8_t)(q->px[ty + k / 4][tx + k % 4 * 2] | q->px[ty + k / 4][tx + k % 4 * 2 + 1] << 4); add(&o, t, 32); }
    }
    for (int i = 0; i < nput; i++) if (put[i].palette >= 0 && (nt > 0x1000 || (int)np - put[i].palette > 15)) { snprintf(err, errn, "line %d: palette: the sprite is too big for it", put[i].line); goto fail; }
    if (nt > 0xFFFF || o.bad) { snprintf(err, errn, "the sprite gets too big"); goto fail; }
    wr16(o.d + 6, (uint32_t)nt);
    if (!nput && (np == cur[5] || cur[4] != 2)) add(&o, cur + anims, n - anims);
    else if (cur[4] != 2 || !put_all(cur + anims, n - anims, pic, npic, put, nput, (int)np, (int)np - cur[5], &o, parts)) { snprintf(err, errn, "the animations of this sprite cannot be changed"); goto fail; }
    if (o.bad) { snprintf(err, errn, "not enough memory"); goto fail; }
    err[0] = 0;
    for (int i = 0; i < nput && !err[0]; i++) if (put[i].hit != 1) snprintf(err, errn, put[i].hit ? "line %d: not in every frame, one is full" : "line %d: there is no such animation, frame or mark, nothing was changed by it", put[i].line);
    for (int i = 0; i < nrec && !err[0]; i++) if (!rec[i].hit) snprintf(err, errn, "line %d: there is no such colour there, nothing was changed by it", rec[i].line);
    free(pic); free(put); free(rec); free(own); *out_n = o.n; return o.d;
fail:
    free(o.d); free(pic); free(put); free(rec); free(own); return NULL;
}
