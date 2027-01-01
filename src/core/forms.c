/* Transformations of mods. They are one more special attack of a fighter (line 7 of skill_goku, skill_gohan ...) that powers up as Kaio-ken does, with
   values, a scene and colours of its own. The game does the rest itself: turns, changed values, the exhaustion afterwards, leaving the fight.
   The forms of a file are stages of that attack: the second is offered while he is in the first, with the values of the attack's second level, and
   so on. Stage and level stand in a byte of the fighter the game never uses, so snapshots hold them. GPL-3.0-or-later. */
#include "forms.h"
#include "hooks.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GOKU 1
#define PARTY 6                             /* Goku, Gohan, Piccolo, Krillin, Tien, Yamcha: characters 1 to 6 */
#define F_ID 0x28                           /* u16: the character */
#define F_CONDITIONS 0x136                  /* bit 1: powered up */
#define F_FORM 0x185                        /* u8, unused by the game: low 5 bits palette of the form + 1 (0 = none), above them the stage offered */
#define F_SKILLS 0x22C                      /* u8 each: level of the skill, 0 = not learned */
#define F_AT 0x34                           /* where it stands; effects that stay with it point here */
#define F_FLAMES 0x1C0                      /* the effect that runs round him while powered up, or 0 */
#define FLAMES_GAUGE 0x80D4003u             /* effects: the gauge is full */
#define FLAMES_KAIOKEN 0x80D4004u           /* powered up */
#define SPARKS 0x80D2066u                   /* paralysed (in ef/esp/pe000) */
#define BOLT 0x80E6001u                     /* an effect with a picture of lightning */
#define AURA 0x80D4015u                     /* ours: + stage */
#define OWN_SKILLS 7                        /* the game's skills per character; the line behind them is ours */
#define STAGES 5                            /* a skill has five levels */
#define NEEDS 3
#define CLOTHES 10                          /* clothes with this number and above are those of mods */

typedef struct { int like, nneeds, needs[NEEDS], level[NEEDS], nor, or_[NEEDS], palette, aura, sparks, name, help, direct, effect; } Form;
/* needs: a skill from 1, or 0 = the flag "level" of the story; or_: flags that are enough alone; direct: he need not go through the forms before it; aura, sparks: RRGGBB or -1; effect: number of its aura */
static Form forms[PARTY][STAGES];           /* set by the mods at the start, never while the game runs */
static int nforms[PARTY], auras;            /* auras: the effects are in the game's file */
static uint32_t own_at[PARTY];              /* their skills; always the same place, known once a list was opened */
static uint32_t clothes[2][PARTY];          /* bit k: a mod has the picture of clothes k (10 to 31): for fights, for the map. Both must be there */
static const char *const names[PARTY] = { "goku", "gohan", "pikkoro", "kuririn", "tenshin", "yamcha" };
#define EACH(w, k) for (int w = 0; w < PARTY; w++) for (int k = 0; k < nforms[w]; k++)

static int hex6(const char *s, int *v) { if (strlen(s) != 6 || s[strspn(s, "0123456789abcdefABCDEF")]) return 0; *v = (int)strtol(s, NULL, 16); return 1; }

int forms_read(char *text, int use, char *err, size_t errn) {
    Form all[STAGES]; int line = 1, n = 0, who = 0;
#define FAIL(...) do { int k_ = snprintf(err, errn, "line %d: ", line); if (k_ > 0 && (size_t)k_ < errn) snprintf(err + k_, errn - (size_t)k_, __VA_ARGS__); return -1; } while (0)
#define WHOLE(f) do { if (!(f)->nneeds || !(f)->palette) FAIL("needs and palette must be there for every form"); \
        if ((f) == all ? !(f)->like : !(f)->name || !(f)->help) FAIL((f) == all ? "like must be there" : "name and help must be there from the second form on"); } while (0)
    for (char *p = text; *p; line++) {
        char *e = p + strcspn(p, "\n"), *next = *e ? e + 1 : e; *e = 0;
        char *h = strchr(p, '#'), key[24], val[24], rest[4]; if (h) *h = 0;
        int a, b;
        if (p[strspn(p, " \t\r")] == 0) { p = next; continue; }
        if (*p == '[') {
            if (n) WHOLE(&all[n - 1]);
            if (n == STAGES) FAIL("%d forms at most", STAGES);
            memset(&all[n], 0, sizeof *all); all[n].aura = all[n].sparks = -1; n++; p = next; continue;
        }
        if (!n && sscanf(p, " character = %23[a-z] %3s", val, rest) == 1) {
            for (who = 0; who < PARTY && strcmp(names[who], val); who++) ;
            if (who == PARTY) FAIL("character: goku, gohan, pikkoro, kuririn, tenshin or yamcha expected");
            p = next; continue;
        }
        if (!n) FAIL("[name of the form] must come first");
        Form *f = &all[n - 1];
        if (sscanf(p, " needs = skill %d level %d %3s", &a, &b, rest) == 2) {
            if (a < 1 || a > OWN_SKILLS || b < 1 || b > 5) FAIL("skill 1 to %d and level 1 to 5 expected", OWN_SKILLS);
            if (f->nneeds == NEEDS) FAIL("needs: %d at most", NEEDS);
            f->needs[f->nneeds] = a; f->level[f->nneeds++] = b;
        } else if (sscanf(p, " needs = flag %d %3s", &a, rest) == 1 || (b = sscanf(p, " or = flag %d %3s", &a, rest) == 1 ? -1 : 0)) {
            int alone = p[strspn(p, " \t")] == 'o';
            if (a < 1 || a > 3499) FAIL("flag 1 to 3499 expected");
            if ((alone ? f->nor : f->nneeds) == NEEDS) FAIL("%s: %d at most", alone ? "or" : "needs", NEEDS);
            if (alone) f->or_[f->nor++] = a; else { f->needs[f->nneeds] = 0; f->level[f->nneeds++] = a; }
        } else if (sscanf(p, " %23[a-z] = %23s %3s", key, val, rest) == 2) {
            char *end; a = (int)strtol(val, &end, 10); int number = !*end;
            if (!strcmp(key, "aura") || !strcmp(key, "sparks")) { if (!hex6(val, key[0] == 'a' ? &f->aura : &f->sparks)) FAIL("%s: a colour like FFC800 expected", key); }
            else if (!strcmp(key, "like")) { if (!number || a < 6 || a > OWN_SKILLS) FAIL("like: a special attack, 6 or 7"); f->like = a; }
            else if (!strcmp(key, "palette")) { if (!number || a < 1 || a > 15) FAIL("palette: 1 to 15"); f->palette = a; }
            else if (!strcmp(key, "direct")) { if (!number || a < 0 || a > 1) FAIL("direct: 0 or 1"); f->direct = a; }
            else if (!strcmp(key, "name") || !strcmp(key, "help")) { if (!number || a < 1 || a > 255) FAIL("%s: a line of btl_mes_BLAST, 1 to 255", key); *(key[0] == 'n' ? &f->name : &f->help) = a; }
            else FAIL("like, needs, or, palette, aura, sparks, direct, name or help expected, not %s", key);
        } else FAIL("like = 6, needs = skill 6 level 5 or palette = 2 expected");
        for (int i = 0; i < n - 1; i++) if (f->palette && all[i].palette == f->palette) FAIL("every form needs a palette of its own");
        p = next;
    }
    if (!n) FAIL("there is no form in it");
    WHOLE(&all[n - 1]);
    for (int i = 0; i < n; i++) if (all[i].sparks >= 0 && all[i].aura < 0) FAIL("sparks only together with aura");
    if (use) { memcpy(forms[who], all, sizeof all); nforms[who] = n; auras = 0; }
    return n;
#undef FAIL
#undef WHOLE
}

unsigned forms_hash(unsigned h) {
    EACH(w, k) {
        const Form *f = &forms[w][k]; int v[12 + 3 * NEEDS] = { f->like, f->nneeds, f->palette, f->aura, f->sparks, f->name, f->help, auras, k, w, f->nor, f->direct };
        for (int i = 0; i < NEEDS; i++) { v[12 + 3 * i] = f->needs[i]; v[13 + 3 * i] = f->level[i]; v[14 + 3 * i] = f->or_[i]; }
        for (size_t i = 0; i < sizeof v / sizeof *v; i++) h = (h ^ (unsigned)v[i]) * 16777619u;
    }
    for (int w = 0; w < PARTY; w++) if (clothes[0][w] & clothes[1][w]) h = (h ^ (clothes[0][w] & clothes[1][w]) ^ (unsigned)w) * 16777619u;
    return h;
}

/* Clothes of mods: new files btl/pc/bat_<name>NN.chr and fld/chr/pc/<name>NN.chr with a number from 10 on. */
void clothes_added(const char *path) {
    for (int i = 0, n; i < 2 * PARTY; i++) {
        int w = i / 2; char head[32]; int l = snprintf(head, sizeof head, i & 1 ? "fld/chr/pc/%s" : w ? "btl/pc/bat_%s" : "btl/pc/bat_%s_", names[w]); const char *p = path + l;
        if (_strnicmp(path, head, (size_t)l) || p[0] < '1' || p[0] > '3' || p[1] < '0' || p[1] > '9' || _stricmp(p + 2, ".chr")) continue;
        if ((n = (p[0] - '0') * 10 + p[1] - '0') < 32) clothes[i & 1][w] |= 1u << n;
    }
}

/* ---- the auras: the game's flames (and lightning) once more, in other colours, in the files of effects that stay loaded through a fight ----
   .esp: magic, number, size, u16, u16 count, then per effect u32 number, u16 place, u16; all places count from the start of the file. An effect is a
   row of 10 bytes each (u16 start, end, emitter, parent, u8 depth, flags) up to FFFF. Emitter: u16 life, places of its 11 parts, 6 bytes more. Part 3
   is the picture: 6 bytes before it, then u16 time, 2 bytes, u8 texture, u8 palette, ... .evd (LZ-packed): 12 bytes, then a header with the numbers of
   textures and palettes at 14 and 15, place and size of pixels and colours at 16, and the tables at 32. */
typedef struct { uint8_t *d; size_t n, cap; } Buf;
static uint32_t g16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t g32(const uint8_t *p) { return g16(p) | g16(p + 2) << 16; }
static void p16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void p32(uint8_t *p, uint32_t v) { p16(p, v); p16(p + 2, v >> 16); }

static uint8_t *unpack(const uint8_t *s, size_t n, size_t *out) {
    if (n < 4 || s[0] != 0x10) return NULL;
    size_t len = g32(s) >> 8, o = 0, p = 4; uint8_t *d = len && len < 0x100000 ? malloc(len) : NULL; if (!d) return NULL;
    while (o < len) {
        if (p >= n) { free(d); return NULL; }
        for (int f = s[p++], i = 0; i < 8 && o < len; i++, f <<= 1) {
            if (!(f & 0x80)) { if (p >= n) { free(d); return NULL; } d[o++] = s[p++]; continue; }
            if (p + 2 > n) { free(d); return NULL; }
            size_t k = (s[p] >> 4) + 3u, back = ((s[p] & 15u) << 8 | s[p + 1]) + 1u; p += 2;
            if (back > o) { free(d); return NULL; }
            while (k-- && o < len) { d[o] = d[o - back]; o++; }
        }
    }
    *out = len; return d;
}
static uint8_t *pack(const uint8_t *s, size_t n, size_t *out) {
    uint8_t *d = malloc(4 + n + n / 8 + 8); if (!d) return NULL;
    size_t o = 4, p = 0; p32(d, 0x10 | (uint32_t)n << 8);
    while (p < n) {
        size_t flag = o++; d[flag] = 0;
        for (int i = 0; i < 8 && p < n; i++) {
            size_t best = 0, at = 0;
            for (size_t b = 1; b <= p && b <= 4096 && best < 18; b++) { size_t k = 0; while (k < 18 && p + k < n && s[p + k] == s[p + k - b]) k++; if (k > best) { best = k; at = b; } }
            if (best < 3) { d[o++] = s[p++]; continue; }
            d[flag] |= (uint8_t)(0x80 >> i); d[o++] = (uint8_t)((best - 3) << 4 | (at - 1) >> 8); d[o++] = (uint8_t)(at - 1); p += best;
        }
    }
    *out = o; return d;
}

/* Place of an effect's row, 0 = there is none or the file is damaged. Afterwards its row, its emitters and the heads of their pictures can be read. */
static size_t effect_at(const Buf *b, uint32_t number) {
    if (b->n < 16) return 0;
    for (size_t i = 0, k = g16(b->d + 14); i < k && 24 + 8 * i <= b->n; i++) {
        if (g32(b->d + 16 + 8 * i) != number) continue;
        size_t at = g16(b->d + 20 + 8 * i);
        for (size_t q = at; ; q += 10) {
            if (!q || q + 2 > b->n) return 0;
            if (g16(b->d + q) == 0xFFFF) return at;
            size_t em = q + 10 > b->n ? 0 : g16(b->d + q + 4); if (!em || em + 30 > b->n) return 0;
            size_t pic = g16(b->d + em + 8); if (pic < 6 || pic + 14 > b->n) return 0;
        }
    }
    return 0;
}
static size_t add(Buf *b, const uint8_t *s, size_t n, size_t align) {      /* behind the end; gives the place, 0 = no room (places have 16 bits) */
    while (b->n % 4 != align % 4 && b->n < b->cap) b->d[b->n++] = 0;
    if (b->n + n > b->cap) return 0;
    memcpy(b->d + b->n, s, n); b->n += n; return b->n - n;
}
/* Room for more numbers in the list at the front: everything behind it moves, and every place with it. */
static int esp_grow(Buf *b, int more) {
    size_t k = g16(b->d + 14), list = 16 + 8 * k, by = 8 * (size_t)more; if (list > b->n || b->n + by > b->cap) return 0;
    uint8_t *mark = calloc(1, b->n); if (!mark) return 0;                  /* 1 = a line of a row stands here, 2 = an emitter */
    for (size_t i = 0; i < k; i++) {
        size_t at = effect_at(b, g32(b->d + 16 + 8 * i)); if (!at) { free(mark); return 0; }
        for (; g16(b->d + at) != 0xFFFF; at += 10) { mark[at] |= 1; mark[g16(b->d + at + 4)] |= 2; }
    }
    for (size_t i = 0; i < b->n; i++) {
        if (mark[i] & 1) p16(b->d + i + 4, g16(b->d + i + 4) + (uint32_t)by);
        if (mark[i] & 2) for (int j = 1; j < 12; j++) { uint32_t v = g16(b->d + i + 2 * j); if (v) p16(b->d + i + 2 * j, v + (uint32_t)by); }
    }
    for (size_t i = 0; i < k; i++) p16(b->d + 20 + 8 * i, g16(b->d + 20 + 8 * i) + (uint32_t)by);
    free(mark); memmove(b->d + list + by, b->d + list, b->n - list); memset(b->d + list, 0, by); b->n += by; return 1;
}

typedef struct { int from, rgb; } Recolour;
static Recolour newpal[31]; static int nnewpal, pal0;                      /* palettes to be added behind the pal0 of the file */
static int palette_for(int from, int rgb) {                                /* its number, -1 = too many */
    for (int i = 0; i < nnewpal; i++) if (newpal[i].from == from && newpal[i].rgb == rgb) return pal0 + i;
    if (from >= pal0 || nnewpal == 31 || pal0 + nnewpal >= 32) return -1;
    newpal[nnewpal].from = from; newpal[nnewpal].rgb = rgb; return pal0 + nnewpal++;
}
static size_t picture(Buf *b, size_t pic, int rgb) {                       /* the picture of an emitter once more, in another colour */
    uint8_t c[20]; if (pic < 6 || pic + 14 > b->n || g16(b->d + pic + 12) != 0xFFFF) return 0;
    memcpy(c, b->d + pic - 6, 20); int p = palette_for(c[11], rgb); if (p < 0) return 0;
    c[11] = (uint8_t)p; size_t at = add(b, c, 20, pic - 6); return at ? at + 6 : 0;
}
static size_t part_end(const Buf *b, size_t v, int j) {                    /* parts of one kind lie in a row: it ends before the next one */
    size_t e = v + 0x60;
    for (size_t i = 0, k = g16(b->d + 14); i < k; i++) {
        size_t at = effect_at(b, g32(b->d + 16 + 8 * i)); if (!at) continue;
        for (; g16(b->d + at) != 0xFFFF; at += 10) for (int q = j < 3 ? 1 : j; q <= (j < 3 ? 2 : j); q++) { size_t o = g16(b->d + g16(b->d + at + 4) + 2 * q); if (o > v && o < e) e = o; }
    }
    return e < b->n ? e : b->n;
}
static int aura_add(Buf *b, const Buf *states, size_t entry, const Form *f) {
    uint8_t row[10 * 16 + 2], em[30]; size_t n = 0, at = effect_at(b, FLAMES_KAIOKEN); if (!at) return 0;
    for (; g16(b->d + at) != 0xFFFF; at += 10) {
        if (n == 16) return 0;
        memcpy(em, b->d + g16(b->d + at + 4), 30); size_t pic = picture(b, g16(em + 8), f->aura), e;
        if (!pic) return 0;
        p16(em + 8, (uint32_t)pic); if (!(e = add(b, em, 30, 0))) return 0;
        memcpy(row + 10 * n, b->d + at, 10); p16(row + 10 * n++ + 4, (uint32_t)e);
    }
    if (f->sparks >= 0) {                                             /* they move as those of the paralysed, whose file is another */
        size_t bolt = effect_at(b, BOLT), from[40], to[40]; int nc = 0; if (!(at = effect_at(states, SPARKS)) || !bolt) return 0;
        bolt = picture(b, g16(b->d + g16(b->d + bolt + 4) + 8), f->sparks); if (!bolt) return 0;
        for (; g16(states->d + at) != 0xFFFF; at += 10) {
            if (n == 16) return 0;
            memcpy(em, states->d + g16(states->d + at + 4), 30);
            for (int j = 1; j < 12; j++) {
                size_t v = g16(em + 2 * j), c = 0; if (!v) continue;
                if (j == 4) { p16(em + 8, (uint32_t)bolt); continue; }
                while ((int)c < nc && from[c] != v) c++;
                if ((int)c == nc) {
                    size_t end = part_end(states, v, j); if (v < 8 || v > end || nc == 40) return 0;
                    size_t o = add(b, states->d + v - 8, end - v + 8, v); if (!o) return 0;
                    from[nc] = v; to[nc++] = o + 8;
                }
                p16(em + 2 * j, (uint32_t)to[c]);
            }
            size_t e = add(b, em, 30, 0); if (!e) return 0;
            memcpy(row + 10 * n, states->d + at, 10); p16(row + 10 * n++ + 4, (uint32_t)e);
        }
    }
    p16(row + 10 * n, 0xFFFF); if (!(at = add(b, row, 10 * n + 2, 0))) return 0;
    p32(b->d + entry, AURA + (uint32_t)f->effect); p16(b->d + entry + 4, (uint32_t)at); return 1;
}
/* A colour of the game's effect: what is white in it stays white, the rest becomes rgb, as bright as it was. */
static uint32_t recolour(uint32_t c, int rgb) {
    int q[3] = { c & 31, c >> 5 & 31, c >> 10 & 31 }, hi = 0, lo = 31; uint32_t r = c & 0x8000;
    for (int i = 0; i < 3; i++) { if (q[i] > hi) hi = q[i]; if (q[i] < lo) lo = q[i]; }
    for (int i = 0; i < 3; i++) { int w = rgb >> (16 - 8 * i) & 255; r |= (uint32_t)((w * (hi - lo) + 255 * lo) / 255) << 5 * i; }
    return r;
}
static uint8_t *evd_grow(const uint8_t *v, size_t n, size_t *out) {        /* v: unpacked, checked; with the new palettes */
    static const int colours[8] = { 0, 32, 4, 16, 256, 0, 8, 0 };
    const uint8_t *t = v + 12; size_t tabs = 32 + 8 * ((size_t)t[14] + t[15]), px = g32(t + 16), co = g32(t + 24), cos = g32(t + 28), by = 8 * (size_t)nnewpal, room = 12 + co + cos + by + 528 * (size_t)nnewpal + 4;
    (void)n; uint8_t *o = calloc(1, room); if (!o) return NULL;
    memcpy(o, v, 12 + tabs); memcpy(o + 12 + tabs + by, t + tabs, co + cos - tabs); uint8_t *w = o + 12; size_t used = cos;
    for (int i = 0; i < nnewpal; i++) {
        const uint8_t *e = t + 32 + 8 * ((size_t)t[14] + (size_t)newpal[i].from); uint32_t f = g32(e), at = g32(e + 4); size_t m = f < 8 ? 2 * (size_t)colours[f] : 0;
        if (!m || at > cos || m > cos - at) { free(o); return NULL; }
        used = (used + 15) & ~(size_t)15; p32(w + tabs + 8 * i, f); p32(w + tabs + 8 * i + 4, (uint32_t)used);
        for (size_t k = 0; k < m; k += 2) p16(w + co + by + used + k, recolour(g16(t + co + at + k), newpal[i].rgb));
        used += m;
    }
    w[15] = (uint8_t)(w[15] + nnewpal); p32(w + 16, (uint32_t)(px + by)); p32(w + 24, (uint32_t)(co + by)); p32(w + 28, (uint32_t)used);
    *out = (12 + co + by + used + 3) & ~(size_t)3; p32(w + 8, (uint32_t)*out); p32(o + 8, (uint32_t)*out); return o;
}
int forms_want_auras(void) { EACH(w, k) if (forms[w][k].aura >= 0) return 1; return 0; }
int forms_auras(const uint8_t *esp, size_t nesp, const uint8_t *evd, size_t nevd, const uint8_t *states, size_t nstates, uint8_t **oesp, size_t *noesp, uint8_t **oevd, size_t *noevd) {
    int want = 0, ok = 0, made = 0; Buf b = { malloc(0x10000), nesp, 0xFFFC }, s = { (uint8_t *)(uintptr_t)states, nstates, nstates }; size_t nv = 0, ng = 0; uint8_t *v = unpack(evd, nevd, &nv), *g = NULL;
    EACH(w, i) if (forms[w][i].aura >= 0) forms[w][i].effect = want++;
    *oesp = *oevd = NULL; auras = nnewpal = 0;
    if (b.d && v && nesp >= 16 && nesp <= 0xC000 && nv >= 44 && nstates >= 16 + 8 * 64 && g16(states + 14) <= 64) {
        const uint8_t *t = v + 12; size_t tabs = 32 + 8 * ((size_t)t[14] + t[15]), px = g32(t + 16), pxs = g32(t + 20), co = g32(t + 24), cos = g32(t + 28);
        memcpy(b.d, esp, nesp); while (b.n > 16 && !b.d[b.n - 1]) b.n--;     /* (the file is filled up with zeros) */
        size_t k = g16(b.d + 14), at = 16 + 8 * k; pal0 = t[15]; b.n = (b.n + 7) & ~(size_t)3; if (b.n > nesp) b.n = nesp;
        ok = tabs <= px && px <= co && pxs <= co - px && co <= nv - 12 && cos <= nv - 12 - co && k + (size_t)want <= 63 && esp_grow(&b, want);
        EACH(w, i) if (ok && forms[w][i].aura >= 0) {      /* one there is no room for keeps the red flames */
            size_t n = b.n; int p = nnewpal;
            if (aura_add(&b, &s, at, &forms[w][i])) made++;
            else { size_t red = effect_at(&b, FLAMES_KAIOKEN); b.n = n; nnewpal = p; ok = red != 0; p32(b.d + at, AURA + (uint32_t)forms[w][i].effect); p16(b.d + at + 4, (uint32_t)red); }
            at += 8;
        }
        ok = ok && made;
        if (ok) { p16(b.d + 14, (uint32_t)(k + (size_t)want)); while (b.n % 4) b.d[b.n++] = 0; p32(b.d + 8, (uint32_t)b.n); ok = (g = evd_grow(v, nv, &ng)) && (*oevd = pack(g, ng, noevd)); }
    }
    free(v); free(g);
    if (!ok) { free(b.d); return 0; }
    *oesp = b.d; *noesp = b.n; auras = 1; return made < want ? 2 : 1;
}

/* ---- in the game ---- */
static int who_of(uint32_t f) { uint32_t id = RD16(f + F_ID); return id >= 1 && id <= PARTY && nforms[id - 1] ? (int)id - 1 : -1; }      /* -1: nobody with forms */
static int stage_of(uint32_t f, int w) { int p = (int)(RD8(f + F_FORM) & 31) - 1; for (int i = 0; i < nforms[w]; i++) if (forms[w][i].palette == p) return i; return -1; }
static int flag(uint32_t n) { uint32_t fl = RD32(rt_at_flag_asked + 28); return n < RD32(fl + 8) && (RD8(RD32(fl) + (n >> 3)) >> (n & 7) & 1); }      /* the story's flags: bits, ?, how many */
static int learned(uint32_t own, int w, int k) {
    const Form *f = &forms[w][k];
    for (int i = 0; i < f->nor; i++) if (flag((uint32_t)f->or_[i])) return 1;
    for (int i = 0; i < f->nneeds; i++) if (f->needs[i] ? (int)RD8(own + F_SKILLS + (uint32_t)f->needs[i] - 1) < f->level[i] : !flag((uint32_t)f->level[i])) return 0;
    return 1;
}

/* The list of special attacks gets our line: the first form, or the one after that he is in, or the highest he can reach directly. Its level says which, 0 = not yet. */
uint32_t rt_hook_specials_listed(Cpu *c) {
    uint32_t end = c->r[13] + 0x10, own = RD32(c->r[13] + 0x7C), f = c->r[4]; int w = who_of(f);
    if (w < 0 || RD32(end) != OWN_SKILLS) return 0;
    int now = stage_of(f, w), k = now < 0 ? 0 : now + 1 < nforms[w] && learned(own, w, now + 1) ? now + 1 : now, can = now >= 0 || learned(own, w, 0);
    for (int i = now + 1; i < nforms[w]; i++) if (forms[w][i].direct && learned(own, w, i)) { k = i; can = 1; }
    own_at[w] = own; WR8(own + F_SKILLS + OWN_SKILLS, can ? k + 1 : 0); WR8(f + F_FORM, (RD8(f + F_FORM) & 31) | (uint32_t)k << 5);
    if (can) WR32(end, OWN_SKILLS + 1);
    return 0;
}
/* The game refuses Kaio-ken (skill 5 of Goku, r0 == 1) while powered up; the same goes for a form, unless it is the one after that he is in. */
uint32_t rt_hook_special_whose(Cpu *c) { if (who_of(c->r[4]) >= 0) c->r[0] = GOKU; return 0; }
uint32_t rt_hook_special_chosen(Cpu *c) {
    int w = who_of(c->r[4]); if (w < 0) return 0;
    if (c->r[0] == OWN_SKILLS) { int now = stage_of(c->r[4], w); if (now < 0 || (int)(RD8(c->r[4] + F_FORM) >> 5) <= now) c->r[0] = 5; }
    else if (w != GOKU - 1) c->r[0] = 0;
    return 0;
}
/* Name and explanation stand in the table once per skill, not per level. */
static const Form *offered(int w) { int k = w >= 0 && nforms[w] && own_at[w] ? (int)RD8(own_at[w] + F_SKILLS + OWN_SKILLS) - 1 : 0; return k > 0 && k < nforms[w] ? &forms[w][k] : NULL; }
uint32_t rt_hook_skill_name(Cpu *c) {
    if (c->r[8] != OWN_SKILLS + 1) return 0;
    for (int w = 0; w < PARTY; w++) {                                      /* ("skill_goku") */
        int i = 0; while (names[w][i] && RD8(c->r[5] + 6 + (uint32_t)i) == (uint8_t)names[w][i]) i++;
        const Form *f = names[w][i] ? NULL : offered(w); if (f) c->r[0] = (uint32_t)f->name;
    }
    return 0;
}
uint32_t rt_hook_skill_title(Cpu *c) { const Form *f = c->r[4] == OWN_SKILLS ? offered(who_of(c->r[9])) : NULL; if (f) c->r[0] = (uint32_t)f->name; return 0; }
static int help_who;                         /* only between these two places, a few instructions */
uint32_t rt_hook_skill_help_whose(Cpu *c) { help_who = c->r[3] >= 1 && c->r[3] <= PARTY ? (int)c->r[3] - 1 : -1; return 0; }
uint32_t rt_hook_skill_help(Cpu *c) { const Form *f = c->r[4] == OWN_SKILLS + 1 ? offered(help_who) : NULL; if (f) c->r[1] = (uint32_t)f->help; return 0; }
/* The game's table of looks has seven skills per character; every form looks like one of Goku's. */
uint32_t rt_hook_skill_looks(Cpu *c) {
    uint32_t w = c->r[0] - 1; if (w >= PARTY || !nforms[w] || c->r[1] != OWN_SKILLS) return 0;
    c->r[0] = GOKU; c->r[1] = (uint32_t)forms[w][0].like - 1; return 0;
}
/* A skill works: from now on he is in this form, or in none (Kaio-ken). Only powering up asks for the colours. Nothing changes the values of
   one who is powered up, so from form to form he stops being it for a moment: the game sets it again right behind the new values. */
uint32_t rt_hook_skill_works(Cpu *c) {
    uint32_t f = c->r[11], skill = RD32(c->r[13] + 8); int w = who_of(f);
    if (w < 0) return 0;
    if (skill == OWN_SKILLS) {
        int k = (int)(RD8(f + F_FORM) >> 5); if (k >= nforms[w]) k = 0;
        WR8(f + F_CONDITIONS, RD8(f + F_CONDITIONS) & ~2u); WR8(f + F_FORM, (uint32_t)forms[w][k].palette + 1);
    } else if (skill == 5 && w == GOKU - 1) WR8(f + F_FORM, 0);
    return 0;
}
uint32_t rt_hook_figure_colours(Cpu *c) {
    int w = who_of(c->r[0]), k; if (w < 0) return 0;
    k = stage_of(c->r[0], w);
    if (c->r[2] == 1 && k >= 0) c->r[2] = (uint32_t)forms[w][k].palette;
    else if (c->r[2] == 0) WR8(c->r[0] + F_FORM, 0);
    return 0;
}
/* Clothes from 10 on: the number of the picture is the number of the clothes. Without the mod (a save made with it) the usual ones. */
static uint32_t usual(uint32_t w) { static const uint8_t n[PARTY] = { 2, 6, 2, 1, 2, 2 }; return w < PARTY ? n[w] : 1; }
static uint32_t dressed(uint32_t w, uint32_t cl) { return w < PARTY && cl < 32 && (clothes[0][w] & clothes[1][w]) >> cl & 1 ? cl : usual(w); }
uint32_t rt_hook_figure_clothes(Cpu *c) { if (c->r[4] >= CLOTHES) c->r[3] = dressed(c->r[8], c->r[4]); return 0; }
uint32_t rt_hook_player_clothes(Cpu *c) { uint32_t cl = c->r[1] + 1; if (cl >= CLOTHES && cl < 256) c->r[5] = dressed(c->r[4], cl); return 0; }
uint32_t rt_hook_clothes_drawn(Cpu *c) { if (c->r[4] >= CLOTHES) c->r[4] = c->r[10] == 1 ? 2 : 1; return 0; }      /* (the menu has no picture of them) */
static uint32_t face(uint32_t w) { return w == 1 ? 5 : usual(w); }      /* nobody has drawn faces for them (the next fighter's would come): Gohan's without a hat */
uint32_t rt_hook_clothes_face(Cpu *c) { if (c->r[1] + 1 >= CLOTHES) c->r[1] = face(c->r[10]) - 1; return 0; }
/* Is he in the group? The game answers 0 or 1, ours with his place from 1 (three in front, five behind), so that a script can put a group back. */
uint32_t rt_hook_member_asked(Cpu *c) {
    uint32_t group = RD32(rt_at_member_asked + 0xA8);
    for (uint32_t i = 0; i < 8; i++) { uint32_t f = RD32(group + 4 + 4 * i); if (f && (RD8(f + 0x28) & 0x7F) == c->r[0]) { c->r[0] = i + 1; return rt_at_member_asked + 16; } }
    return 0;
}
uint32_t rt_hook_clothes_picture(Cpu *c) { if (c->r[3] >= CLOTHES) c->r[3] = face(c->r[4] - 1); return 0; }
/* The red flames of a full gauge and of Kaio-ken: a form has its own aura instead, or none (the game takes 0 for "no effect").
   From form to form the old aura still runs, which never happens in the game: it would be forgotten and never end. So the game has to delete it
   first and then comes here again; what we were called with waits on its stack meanwhile. */
#define WAITS 0x464F524Du
uint32_t rt_hook_effect_starts(Cpu *c) {
    uint32_t sp = c->r[13];
    if (RD32(sp) == WAITS && RD32(sp + 20) == ~sp) {
        WR32(sp, 0); WR32(sp + 20, 0); for (uint32_t i = 0; i < 3; i++) c->r[i] = RD32(sp + 4 + 4 * i);
        c->r[14] = RD32(sp + 16); c->r[13] = sp + 24;
    }
    uint32_t f = c->r[1] - F_AT; int w, k;
    if ((c->r[0] != FLAMES_GAUGE && c->r[0] != FLAMES_KAIOKEN) || !c->r[1] || (w = who_of(f)) < 0 || (k = stage_of(f, w)) < 0) return 0;
    uint32_t old = RD32(f + F_FLAMES);
    if (c->r[0] == FLAMES_KAIOKEN && old) {
        c->r[13] = sp = c->r[13] - 24; WR32(sp, WAITS); for (uint32_t i = 0; i < 3; i++) WR32(sp + 4 + 4 * i, c->r[i]);
        WR32(sp + 16, c->r[14]); WR32(sp + 20, ~sp); WR32(f + F_FLAMES, 0);
        c->r[0] = old; c->r[14] = rt_at_effect_starts; return rt_at_effect_delete;
    }
    if (c->r[0] == FLAMES_KAIOKEN && auras && forms[w][k].aura >= 0) { c->r[0] = AURA + (uint32_t)forms[w][k].effect; return 0; }
    c->r[0] = 0; return c->r[14];
}
/* Pieces a mod made for one palette only ("put ... palette 3", modsprite.c): the top 4 bits of the tile, which no sprite of the game uses, say which
   one, counted back from the pixels, because the palettes stand right before them. */
uint32_t rt_hook_piece_drawn(Cpu *c) {
    uint32_t k = c->r[3] >> 12 & 15; if (!k) return 0;
    c->r[3] &= 0xFFF; return RD32(c->r[11] + 0x1C) + 32 * k == RD32(c->r[11] + 0x18) ? 0 : rt_at_piece_next;      /* palette and picture of the animation */
}
