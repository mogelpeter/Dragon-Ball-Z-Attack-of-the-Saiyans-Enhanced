/* Mods: table files and script texts onto the game's own files (modtables.h). The formats are described in docs/ANALYSIS.md; the tool dbzpack
   (tools/dbzpack) does the same for whole files. Everything read here can be damaged or made by hand: every place is checked. GPL-3.0-or-later. */
#include "modtables.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ERR(...) do { snprintf(err, errn, __VA_ARGS__); goto fail; } while (0)
static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t rd16(const uint8_t *p) { return p[0] | p[1] << 8; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void wr16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

/* ---- text cells: UTF-8 (or Windows-1252 when it is not valid UTF-8) with \\ and \xNN -> the game's Windows-1252 ---- */
static const uint16_t cp1252[32] = { 0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
                                     0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178 };
static int hex(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
static int utf8(const uint8_t *s, size_t n, uint32_t *u) {       /* length of the character at s, 0 = not UTF-8 */
    if (s[0] < 0x80) { *u = s[0]; return 1; }
    int k = s[0] >= 0xC2 && s[0] < 0xE0 ? 2 : (s[0] & 0xF0) == 0xE0 ? 3 : 0; if (!k || (size_t)k > n) return 0;
    uint32_t v = s[0] & (k == 2 ? 0x1F : 0x0F);
    for (int i = 1; i < k; i++) { if ((s[i] & 0xC0) != 0x80) return 0; v = v << 6 | (s[i] & 0x3F); }
    *u = v; return k;
}
/* dst has room for n bytes; returns the length or -1 (err) */
long mod_text(const char *src, size_t n, uint8_t *dst, char *err, size_t errn) {
    const uint8_t *s = (const uint8_t *)src; size_t o = 0; int is8 = 1;
    for (size_t i = 0; i < n && is8; ) { uint32_t u; int k = utf8(s + i, n - i, &u); if (!k) is8 = 0; i += (size_t)k; }
    for (size_t i = 0; i < n; ) {
        if (s[i] == '\\') {
            if (i + 1 < n && s[i + 1] == '\\') { dst[o++] = '\\'; i += 2; continue; }
            if (i + 3 < n && s[i + 1] == 'x' && hex(s[i + 2]) >= 0 && hex(s[i + 3]) >= 0) { int v = hex(s[i + 2]) << 4 | hex(s[i + 3]); if (v) { dst[o++] = (uint8_t)v; i += 4; continue; } }
            snprintf(err, errn, "a \\ must be written \\\\ or \\xNN"); return -1;
        }
        uint32_t u = s[i]; int k = 1; if (is8) k = utf8(s + i, n - i, &u); else { dst[o++] = s[i++]; continue; }
        i += (size_t)k;
        if (u && (u < 0x80 || (u >= 0xA0 && u <= 0xFF))) { dst[o++] = (uint8_t)u; continue; }
        int f = -1; for (int c = 0; c < 32; c++) if (u && cp1252[c] == u) f = c;
        if (f < 0) { snprintf(err, errn, "the character U+%04X is not in the game's character set", (unsigned)u); return -1; }
        dst[o++] = (uint8_t)(0x80 + f);
    }
    return (long)o;
}

/* ---- the battle database ---- */
typedef struct { char name[64]; int type; uint32_t at; } Field;          /* type: 1-3 = u8 u16 u32, 4-6 = s8 s16 s32, 7 = text */
typedef struct { const uint8_t *t; size_t n; uint32_t rec, rs, rows; Field f[256]; int nf; int index; } Tab;
static const int tsize[8] = { 0, 1, 2, 4, 1, 2, 4, 2 };

static int bdat_ok(const uint8_t *d, size_t n) { return n >= 8 && rd32(d) && rd32(d) <= 1000 && rd32(d + 4) == n && 8 + 4 * (size_t)rd32(d) <= n; }
static const uint8_t *cstr(const uint8_t *t, size_t n, size_t at) { return at < n && memchr(t + at, 0, n - at) ? t + at : NULL; }
static int tab_find(const uint8_t *d, size_t n, const char *name, Tab *o) {
    if (!bdat_ok(d, n)) return 0;
    uint32_t cnt = rd32(d);
    for (uint32_t i = 0; i < cnt; i++) {
        size_t a = rd32(d + 8 + 4 * i), e = i + 1 < cnt ? rd32(d + 12 + 4 * i) : n; if (a < 8 + 4 * (size_t)cnt || a > e || e > n || e - a < 0x20) return 0;      /* a table never lies over the list of the tables */
        const uint8_t *t = d + a; size_t tn = e - a; if (memcmp(t, "BDAT", 4)) return 0;
        uint32_t names = rd16(t + 6); const uint8_t *nm = cstr(t, tn, names); if (!nm) return 0;
        if (strcmp((const char *)nm, name)) continue;
        o->t = t; o->n = tn; o->index = (int)i; o->rs = rd16(t + 8); o->rec = rd16(t + 10); o->rows = rd16(t + 12); o->nf = 0;
        if (names < 0x20 || (names - 0x20) / 4 > 256 || o->rec < names || o->rec + (size_t)o->rs * o->rows > tn) return 0;
        int nd = (int)((names - 0x20) / 4); size_t p = names + strlen((const char *)nm) + 1;
        for (int k = 0; k < nd; k++) {                                   /* the names stand in any order, each with the place of its descriptor */
            if (p + 5 > tn) return 0;
            uint32_t ds = rd16(t + p); const uint8_t *fn = cstr(t, tn, p + 4); if (!fn || ds < 0x20 || ds + 4 > names || (ds & 3)) return 0;
            Field *f = &o->f[o->nf]; f->type = t[ds + 1]; f->at = rd16(t + ds + 2); if (f->type > 7 || f->at + tsize[f->type] > o->rs) return 0;
            snprintf(f->name, sizeof f->name, "%s", (const char *)fn); p += 4 + strlen((const char *)fn) + 1; p += p & 1;
            if (f->type) o->nf++;
        }
        for (uint32_t r = 0; r < o->rows; r++) for (int k = 0; k < o->nf; k++) if (o->f[k].type == 7 && !cstr(t, tn, rd16(t + o->rec + r * o->rs + o->f[k].at))) return 0;
        return 1;
    }
    return 0;
}
typedef struct { int64_t v; const uint8_t *s; size_t sn; } Cell;
static Cell cell_of(const Tab *t, uint32_t r, const Field *f) {
    const uint8_t *p = t->t + t->rec + r * t->rs + f->at; Cell c = { 0 };
    switch (f->type) {
    case 1: c.v = p[0]; break; case 2: c.v = rd16(p); break; case 3: c.v = rd32(p); break;
    case 4: c.v = (int8_t)p[0]; break; case 5: c.v = (int16_t)rd16(p); break; case 6: c.v = (int32_t)rd32(p); break;
    default: c.s = t->t + rd16(p); c.sn = strlen((const char *)c.s); }
    return c;
}
static int same(const Cell *a, const Cell *b, int type) { return type == 7 ? a->sn == b->sn && !memcmp(a->s, b->s, a->sn) : a->v == b->v; }

static int lang_no(const char *s) {                                     /* a language's column name: 0-5, 6 = "text" (all), -1 = none */
    static const char *const l[7] = { "en", "us", "fr", "gr", "it", "sp", "text" };
    for (int i = 0; i < 7; i++) { const char *a = l[i], *b = s; while (*a && *a == (*b >= 'A' && *b <= 'Z' ? *b + 32 : *b)) a++, b++; if (!*a && !*b) return i; }
    return -1;
}
/* "*2", "/3", "+=5", "-=5": from the value as it is now. Times and divided by leave 0 and less alone (there it means "none") and never make a 0. */
static int change_of(const char *s, int *op, double *by) {
    char *z; if (*s == '*' || *s == '/') { *op = *s; *by = strtod(s + 1, &z); return s[1] >= '0' && s[1] <= '9' && !*z && (*s == '*' || *by > 0); }
    if ((*s == '+' || *s == '-') && s[1] == '=') { *op = *s; *by = (double)strtoll(s + 2, &z, 10); return s[2] >= '0' && s[2] <= '9' && !*z; } return 0;
}
static int64_t changed(int64_t v, int op, double by, int64_t lo, int64_t hi) {
    if ((op == '*' || op == '/') && v <= 0) return v; double r = op == '*' ? v * by : op == '/' ? v / by : op == '+' ? v + by : v - by;
    if (op == '*' || op == '/') { r += 0.5; if (r < 1) r = 1; } return r <= (double)lo ? lo : r >= (double)hi ? hi : (int64_t)r;
}
uint8_t *tab_apply(const uint8_t *cur, size_t n, const Blob *orig, int norig, const char *lang, int only, const char *table, const char *tsv, size_t tn, size_t *out_n, int *cells, char *err, size_t errn) {
    static const int64_t lo[8] = { 0, 0, 0, 0, -0x80, -0x8000, -0x80000000LL, 0 }, hi[8] = { 0, 0xFF, 0xFFFF, 0xFFFFFFFFLL, 0x7F, 0x7FFF, 0x7FFFFFFF, 0 };
    Tab *t = calloc(1, sizeof *t), *o = calloc((size_t)norig + 1, sizeof *o); Cell *c = NULL; uint32_t rows = 0, cap = 0; uint8_t *out = NULL, *pool = malloc(tn + 1); size_t pn = 0; int map[257], rank[257] = { 0 }, ncol = 0, line = 0, lf = -1, me = lang_no(lang), best = 0, textcol = 0;
    *cells = 0;
    if (!t || !o || !pool) ERR("not enough memory");
    if (!tab_find(cur, n, table, t)) ERR("%s.tsv: the game has no table \"%s\"", table, table);
    for (int i = 0; i < norig; i++) if (!tab_find(orig[i].d, orig[i].n, table, &o[i])) o[i].t = NULL;
    for (int k = 0; k < t->nf; k++) if (t->f[k].type == 7 && lang_no(t->f[k].name) >= 0) lf = k;       /* the text column of a text table */
    rows = t->rows; cap = rows + 256; if (!(c = malloc((size_t)cap * (size_t)(t->nf + 1) * sizeof *c))) ERR("not enough memory");
    for (uint32_t r = 0; r < rows; r++) for (int k = 0; k < t->nf; k++) c[r * t->nf + k] = cell_of(t, r, &t->f[k]);
    const char *p = tsv, *end = tsv + tn; if (tn >= 3 && !memcmp(p, "\xEF\xBB\xBF", 3)) p += 3;
    for (int head = 1; p < end; ) {
        const char *e = memchr(p, '\n', (size_t)(end - p)), *next = e ? e + 1 : end; if (!e) e = end; line++;
        while (e > p && e[-1] == '\r') e--;
        const char *q = p; while (q < e && (*q == ' ' || *q == '\t')) q++;
        if (q == e) { p = next; continue; }
        uint32_t row = 0; int fresh = 0, every = 0;
        for (int col = 0; p <= e; col++) {
            const char *x = p, *y = memchr(p, '\t', (size_t)(e - p)); if (!y) y = e; p = y + 1;
            char num[80]; const char *a = x, *b = y; while (a < b && *a == ' ') a++; while (b > a && b[-1] == ' ') b--;
            snprintf(num, sizeof num, "%.*s", (int)(b - a), a);
            if (head) {
                if (!col) { if (strcmp(num, "row")) ERR("%s.tsv: the first line must name the columns, starting with \"row\"", table); continue; }
                if (col > 256) ERR("%s.tsv: too many columns", table);
                map[col] = -1; ncol = col; if (!num[0]) continue;
                for (int k = 0; k < t->nf; k++) if (!strcmp(t->f[k].name, num)) map[col] = k;
                int ln = lf < 0 ? -1 : lang_no(num);
                if (ln >= 0) { map[col] = lf; rank[col] = ln == me ? 4 : ln == 6 ? 3 : only || (ln < 2 && me >= 0 && me < 2) ? 2 : 1; if (rank[col] > best) { best = rank[col]; textcol = col; } }
                if (map[col] < 0) ERR("%s.tsv: the table has no column \"%s\"", table, num);
                continue;
            }
            char *z;
            if (!col && !strcmp(num, "*")) { every = 1; continue; }     /* all rows */
            if (!col) {
                long v = strtol(num, &z, 10); if (!num[0] || *z || v < 0) ERR("%s.tsv line %d: \"%s\" is not a row number", table, line, num);
                if ((uint32_t)v > rows) ERR("%s.tsv line %d: row %ld leaves a gap (new rows go right after the last, %u)", table, line, v, rows - 1);
                row = (uint32_t)v;
                if (row == rows) {                                       /* a new row starts as a copy of the last */
                    if (!rows || rows >= 0xFFFF) ERR("%s.tsv line %d: no room for a new row", table, line);
                    if (rows == cap) { cap += 256; Cell *nc = realloc(c, (size_t)cap * (size_t)(t->nf + 1) * sizeof *c); if (!nc) ERR("not enough memory"); c = nc; }
                    memcpy(c + (size_t)rows * t->nf, c + (size_t)(rows - 1) * t->nf, (size_t)t->nf * sizeof *c); rows++; fresh = 1; ++*cells;
                }
                continue;
            }
            if (col > ncol || map[col] < 0) { if (!num[0]) continue; ERR("%s.tsv line %d: more cells than column names", table, line); }
            if (!num[0]) continue;                                         /* an empty cell changes nothing ("" in a text column empties the text) */
            if (rank[col] && (col != textcol || (best == 1 && row < t->rows))) continue;      /* the text of another language */
            const Field *f = &t->f[map[col]]; Cell v = { 0 }; int op; double by;
            if (every && f->type == 7) ERR("%s.tsv line %d, %s: texts cannot be set for all rows", table, line, f->name);
            if (f->type != 7 && (every || change_of(num, &op, &by))) {
                int rel = change_of(num, &op, &by); long long i = strtoll(num, &z, 10); if (!rel && (*z || i < lo[f->type] || i > hi[f->type])) ERR("%s.tsv line %d, %s: \"%s\" is not a number that fits here", table, line, f->name, num);
                for (uint32_t r = every ? 0 : row; r < (every ? rows : row + 1); r++) { Cell *d = &c[(size_t)r * t->nf + map[col]]; int64_t w = rel ? changed(d->v, op, by, lo[f->type], hi[f->type]) : i; if (w != d->v) { d->v = w; ++*cells; } }
                continue;
            }
            if (f->type == 7) {
                char msg[120]; char *u = NULL; size_t un = (size_t)(y - x); const char *us = x;
                if (un >= 2 && x[0] == '"' && y[-1] == '"') {            /* quoted by a spreadsheet: "" is one " */
                    if (!(u = malloc(un))) ERR("not enough memory"); size_t w = 0;
                    for (const char *s = x + 1; s < y - 1; s++) { u[w++] = *s; if (*s == '"' && s + 1 < y - 1 && s[1] == '"') s++; }
                    us = u; un = w;
                }
                long g = mod_text(us, un, pool + pn, msg, sizeof msg); free(u); if (g < 0) ERR("%s.tsv line %d, %s: %s", table, line, f->name, msg);
                if (!strcmp(f->name, "file") && (g < 4 || g > 15 || memcmp(pool + pn, "ene", 3)))      /* the game stops at another name, and has 16 bytes for it */
                    ERR("%s.tsv line %d: a sprite's name must begin with \"ene\" and have at most 15 letters", table, line);
                v.s = pool + pn; v.sn = (size_t)g; pn += (size_t)g;       /* never more than the file's own bytes */
            } else {
                long long i = strtoll(num, &z, 10); if (!num[0] || *z) ERR("%s.tsv line %d, %s: \"%s\" is not a whole number", table, line, f->name, num);
                if (i < lo[f->type] || i > hi[f->type]) ERR("%s.tsv line %d, %s: %lld is outside %lld..%lld", table, line, f->name, i, (long long)lo[f->type], (long long)hi[f->type]);
                v.v = i;
            }
            int untouched = 0;
            for (int i = 0; i < norig && !fresh && !untouched; i++) if (o[i].t && o[i].nf == t->nf && row < o[i].rows) { Cell w = cell_of(&o[i], row, &o[i].f[map[col]]); untouched = same(&v, &w, f->type); }
            Cell *d = &c[(size_t)row * t->nf + map[col]];
            if (!untouched && !same(d, &v, f->type)) { *d = v; ++*cells; }
        }
        head = 0; p = next;
    }
    /* the table again: its head, the records, the texts */
    size_t need = t->rec + (size_t)t->rs * rows; for (size_t i = 0; i < (size_t)rows * t->nf; i++) if (t->f[i % t->nf].type == 7) need += c[i].sn + 1;
    size_t before = (size_t)(t->t - cur), after = n - before - t->n, len = (need + 15) & ~(size_t)15;
    if (before + len + after > BDAT_MAX) ERR("%s.tsv: the battle data would get %u bytes, the game has room for %u", table, (unsigned)(before + len + after), BDAT_MAX);
    if (!(out = calloc(1, before + len + after))) ERR("not enough memory");
    memcpy(out, cur, before); uint8_t *w = out + before; memcpy(w, t->t, t->rec); wr16(w + 12, rows);
    size_t at = t->rec + (size_t)t->rs * rows;
    for (uint32_t r = 0; r < rows; r++) {
        uint8_t *rec = w + t->rec + (size_t)r * t->rs;
        for (int k = 0; k < t->nf; k++) {
            Cell *x = &c[(size_t)r * t->nf + k]; uint8_t *d = rec + t->f[k].at; int sz = tsize[t->f[k].type];
            if (t->f[k].type == 7) { if (at > 0xFFFF) ERR("%s.tsv: the texts of this table are too long", table); wr16(d, (uint32_t)at); memcpy(w + at, x->s, x->sn); at += x->sn + 1; }
            else if (sz == 1) d[0] = (uint8_t)x->v; else if (sz == 2) wr16(d, (uint32_t)x->v); else wr32(d, (uint32_t)x->v);
        }
    }
    memcpy(w + len, t->t + t->n, after);
    for (uint32_t i = (uint32_t)t->index + 1; i < rd32(out); i++) wr32(out + 8 + 4 * i, (uint32_t)(rd32(cur + 8 + 4 * i) + len - t->n));
    *out_n = before + len + after; wr32(out + 4, (uint32_t)*out_n);
    free(t); free(o); free(c); free(pool); return out;
fail:
    free(t); free(o); free(c); free(pool); free(out); return NULL;
}

/* ---- script texts: section 2 of a script ("SB  ", six section places at +8): u32, u32 count, u32 place[count], the strings ---- */
static int sb_table(const uint8_t *d, size_t n, size_t *at, uint32_t *cnt) {
    if (n < 0x40 || memcmp(d, "SB  ", 4)) return 0;
    size_t a = rd32(d + 16); if (a > n || n - a < 8) return 0;
    uint32_t c = rd32(d + a + 4); if (c > 100000 || (n - a - 8) / 4 < c) return 0;
    size_t base = a + 8 + 4 * (size_t)c; for (uint32_t i = 0; i < c; i++) if (!cstr(d, n, base + rd32(d + a + 8 + 4 * i))) return 0;
    *at = a; *cnt = c; return 1;
}
static const char *sb_str(const uint8_t *d, size_t at, uint32_t cnt, uint32_t i) { return (const char *)d + at + 8 + 4 * (size_t)cnt + rd32(d + at + 8 + 4 * i); }

uint8_t *sb_apply(const uint8_t *cur, size_t n, Blob orig, const int *num, char *const *text, int count, size_t *out_n, int *cells, char *err, size_t errn) {
    size_t at, oat; uint32_t cnt, ocnt; const char **s = NULL; uint8_t *out = NULL, **mine = NULL; *cells = 0;
    if (!sb_table(cur, n, &at, &cnt)) ERR("the script is damaged");
    int have = sb_table(orig.d, orig.n, &oat, &ocnt);
    s = calloc(cnt + 1, sizeof *s); mine = calloc((size_t)count + 1, sizeof *mine); if (!s || !mine) ERR("not enough memory");
    for (uint32_t i = 0; i < cnt; i++) s[i] = sb_str(cur, at, cnt, i);
    for (int i = 0; i < count; i++) {
        char msg[120]; size_t l = strlen(text[i]);
        if (num[i] < 0 || (uint32_t)num[i] >= cnt) ERR("there is no text %d (the script has %u)", num[i], cnt);
        if (!(mine[i] = malloc(l + 1))) ERR("not enough memory");
        long g = mod_text(text[i], l, mine[i], msg, sizeof msg); if (g < 0) ERR("text %d: %s", num[i], msg);
        mine[i][g] = 0;
        if (have && (uint32_t)num[i] < ocnt && !strcmp((char *)mine[i], sb_str(orig.d, oat, ocnt, (uint32_t)num[i]))) continue;     /* not changed by the mod */
        if (strcmp(s[num[i]], (char *)mine[i])) { s[num[i]] = (char *)mine[i]; ++*cells; }
    }
    size_t len = 8 + 4 * (size_t)cnt; for (uint32_t i = 0; i < cnt; i++) len += strlen(s[i]) + 1;
    size_t next = n; for (int k = 0; k < 6; k++) { size_t o = rd32(cur + 8 + 4 * k); if (o > at && o < next) next = o; }
    size_t room = next - at, grow = len <= room ? 0 : ((len + 3) & ~(size_t)3) - room, to = at, total = n + grow;      /* the sections behind it move on (all places in them count from their own start) */
    if (!(out = calloc(1, total))) ERR("not enough memory");
    memcpy(out, cur, at); memcpy(out + next + grow, cur + next, n - next);
    if (grow) for (int k = 0; k < 6; k++) { size_t p = rd32(cur + 8 + 4 * k); if (p > at) wr32(out + 8 + 4 * k, (uint32_t)(p + grow)); }
    memcpy(out + to, cur + at, 4); wr32(out + to + 4, cnt);
    size_t o = 0, base = to + 8 + 4 * (size_t)cnt;
    for (uint32_t i = 0; i < cnt; i++) { size_t l = strlen(s[i]) + 1; wr32(out + to + 8 + 4 * i, (uint32_t)o); memcpy(out + base + o, s[i], l); o += l; }
    *out_n = total;
    for (int i = 0; i < count; i++) free(mine[i]); free(mine); free(s); return out;
fail:
    if (mine) for (int i = 0; i < count; i++) free(mine[i]);
    free(mine); free(s); free(out); return NULL;
}
