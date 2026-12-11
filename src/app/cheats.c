/* Reader of the built-in cheat list (cheats_db.c, in the R4 / Action Replay database format) and an Action Replay code executor for main RAM. GPL-3.0-or-later. */
#include "cheats.h"
#include "machine.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

Cheat *g_cheats; int g_ncheats;
static int ci_has(const char *h, const char *n) { size_t l = strlen(n); for (; *h; h++) { size_t k = 0; while (k < l && h[k] && (h[k] | 32) == (n[k] | 32)) k++; if (k == l) return 1; } return 0; }
static char ini[700], title[160];
const char *cheats_title(void) { return title; }

static uint32_t rd_u32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static char *dup_clean(const char *s) {                       /* collapses whitespace and line breaks */
    char *o = malloc(strlen(s) + 1), *w = o; int sp = 0;
    for (; *s; s++) { if (*s == ' ' || *s == '\r' || *s == '\n' || *s == '\t') { sp = 1; continue; } if (sp && w != o) *w++ = ' '; sp = 0; *w++ = *s; }
    *w = 0; return o;
}
static void free_all(void) {
    for (int i = 0; i < g_ncheats; i++) { free(g_cheats[i].name); free(g_cheats[i].note); free(g_cheats[i].words); }
    free(g_cheats); g_cheats = NULL; g_ncheats = 0; title[0] = 0;
}
static Cheat *add(void) { g_cheats = realloc(g_cheats, sizeof(Cheat) * (g_ncheats + 1)); Cheat *c = &g_cheats[g_ncheats++]; memset(c, 0, sizeof *c); c->parent = -1; c->hook = -1; return c; }

void cheats_save(void);
static void ini_save(void) { cheats_save(); }
void cheats_save(void) {
    if (!ini[0]) return;
    FILE *f = fopen(ini, "w"); if (!f) return;
    fprintf(f, "# Enabled cheats (written by the game's Cheats window): on = <folder>/<code name>\n");
    for (int i = 0; i < g_ncheats; i++) if (g_cheats[i].on && !g_cheats[i].folder)
        fprintf(f, "on = %s%s%s\n", g_cheats[i].parent >= 0 ? g_cheats[g_cheats[i].parent].name : "", g_cheats[i].parent >= 0 ? "/" : "", g_cheats[i].name);
    fclose(f);
}
static void ini_load(void) {
    FILE *f = fopen(ini, "r"); if (!f) return; char line[400];
    while (fgets(line, sizeof line, f)) {
        if (strncmp(line, "on = ", 5)) continue; line[strcspn(line, "\r\n")] = 0;
        for (int i = 0; i < g_ncheats; i++) {
            if (g_cheats[i].folder) continue; char key[400];
            snprintf(key, sizeof key, "%s%s%s", g_cheats[i].parent >= 0 ? g_cheats[g_cheats[i].parent].name : "", g_cheats[i].parent >= 0 ? "/" : "", g_cheats[i].name);
            if (!strcmp(key, line + 5)) g_cheats[i].on = 1;
        }
    }
    fclose(f);
}

static void load_db(const char *game, uint32_t crc) {
    const CheatBlock *blk = NULL;
    for (const CheatBlock *k = g_cheat_blocks; k->id; k++) if (!memcmp(k->id, game, 4) && (!blk || k->crc == crc)) blk = k;
    if (!blk) return;
    const uint8_t *d = blk->data; size_t sz = blk->size;
    size_t p = 0;
/* bounded: the text must end inside the buffer, otherwise the entry is cut off at the end of the data */
#define CSTR(align) ({ const char *s = (const char *)d + p; const void *z = p < sz ? memchr(s, 0, sz - p) : NULL; if (!z) { p = sz; s = ""; } else { p += (const char *)z - s + 1; if (align) p = (p + 3) & ~(size_t)3; } s; })
    char *t = dup_clean(CSTR(1)); snprintf(title, sizeof title, "%s", t); free(t);
    if (p + 36 > sz) return;
    int items = d[p] | d[p + 1] << 8; p += 4 + 32;
    int folder = -1, left = 0, skip_left = 0;                     /* skip_left: children of a folder that is left out */
    for (int i = 0; i < items && p + 4 <= sz && g_ncheats < CHEATS_MAX - 8; i++) {   /* the last 8 entries are kept free for our own codes (add_extras); CHEATS_MAX keeps the front end's list array large enough */
        int count = d[p] | d[p + 1] << 8, flags = d[p + 2] | d[p + 3] << 8; p += 4;
        char *name = dup_clean(CSTR(0)), *note = dup_clean(CSTR(1));
        int bl = ci_has(name, "backlight");                  /* the DS backlight codes mean nothing on a PC: left out */
        if (flags & 0x1000) {
            if (bl) { free(name); free(note); skip_left = count; continue; }
            Cheat *c = add(); c->name = *name ? name : strdup("Codes"); if (*name) ; else free(name); c->note = note; c->folder = 1; c->one_only = (flags & 0x100) != 0;
            folder = g_ncheats - 1; left = count; if (!count) folder = -1; continue;
        }
        if (p + 4 > sz) { free(name); free(note); break; }
        size_t nw = rd_u32(d + p) & 0xFFFFFF; p += 4;
        if (nw > (sz - p) / 4) { free(name); free(note); break; }               /* more words than the file holds: stop here */
        if (bl || skip_left > 0) { if (skip_left > 0) skip_left--; free(name); free(note); p += 4 * nw; continue; }
        Cheat *c = add(); c->name = *name ? name : strdup("Code"); if (!*name) free(name); c->note = note;
        c->nwords = (int)(nw & ~(size_t)1); c->words = malloc(4 * (nw + 1)); for (size_t k = 0; k < nw; k++) c->words[k] = rd_u32(d + p + 4 * k); p += 4 * nw;
        if (folder >= 0) { c->depth = 1; c->parent = folder; if (--left <= 0) folder = -1; }
    }
}

/* codes of our own (not in the R4 database): they work through hooks in the recompiled code */
static void add_extras(void) {
    Cheat *f = add(); f->name = strdup("Message speed"); f->note = strdup("Letters of the dialogue appear faster"); f->folder = 1; f->one_only = 1; int fi = g_ncheats - 1;
    static const struct { const char *name, *note; int shift; } x[2] = { { "Faster messages", "Three letters per tick instead of one (hold R for the game's own fast text)", 1 }, { "Instant messages", "Every letter at once (until the next pause in the text)", 2 } };
    for (int i = 0; i < 2; i++) { Cheat *c = add(); c->name = strdup(x[i].name); c->note = strdup(x[i].note); c->depth = 1; c->parent = fi; c->hook = 2; c->hook_shift = x[i].shift; }
}

int cheats_load(const char *game, uint32_t hdr_crc, const char *ini_path) {
    free_all(); snprintf(ini, sizeof ini, "%s", ini_path);
    load_db(game, hdr_crc);
    add_extras();
    int codes = 0; for (int i = 0; i < g_ncheats; i++) codes += !g_cheats[i].folder;
    cheats_classify_all(); ini_load();
    return codes;
}

void cheats_toggle(int i) {
    Cheat *c = &g_cheats[i];
    if (c->folder) { c->open = !c->open; return; }
    if (c->unsupported) return;
    c->on = !c->on;
    if (c->on && c->parent >= 0 && g_cheats[c->parent].one_only)
        for (int k = 0; k < g_ncheats; k++) if (k != i && g_cheats[k].parent == c->parent) g_cheats[k].on = 0;
    ini_save();
}
int cheats_active(void) { int n = 0; for (int i = 0; i < g_ncheats; i++) n += g_cheats[i].on; return n; }
int cheats_writing(void) { for (int i = 0; i < g_ncheats; i++) if (g_cheats[i].on && !g_cheats[i].folder && g_cheats[i].hook != 2) return 1; return 0; }

/* ---- Action Replay executor: main RAM only (0x02000000 mirrored), data codes ---- */
static int in_ram(uint32_t a) { return (a >> 24) == 2; }
/* a pointer read by a B code must point to the game's data in main RAM; 0, program code or anything else means "not there now" (e.g. outside a battle) */
static uint32_t data_lo = 0x02000000;
static int ptr_ok(uint32_t a) { return a >= data_lo && a < 0x02400000 && !(a & 3); }
static uint32_t m32(uint32_t a) { if (!in_ram(a)) return 0; a &= 0x3FFFFC; return rd_u32(ram + a); }
static uint32_t m16(uint32_t a) { if (a == 0x04000130) return ~(uint32_t)host_keys & 0x3FF;      /* KEYINPUT: bit = 0 while pressed */
    if (!in_ram(a)) return 0; a &= 0x3FFFFE; return ram[a] | ram[a + 1] << 8; }
static uint32_t m8(uint32_t a) { return in_ram(a) ? ram[a & 0x3FFFFF] : 0; }
static void w32(uint32_t a, uint32_t v) { if (in_ram(a)) { a &= 0x3FFFFC; ram[a] = v; ram[a + 1] = v >> 8; ram[a + 2] = v >> 16; ram[a + 3] = v >> 24; } }
static void w16(uint32_t a, uint32_t v) { if (in_ram(a)) { a &= 0x3FFFFE; ram[a] = v; ram[a + 1] = v >> 8; } }
static void w8(uint32_t a, uint32_t v) { if (in_ram(a)) ram[a & 0x3FFFFF] = v; }

/* Conditions (3..A) guard everything up to their D0 (end if) or D2 (end of loop and reset), as on the Action Replay; a loop (C) runs its body Y+1 times. */
static void run_code(const uint32_t *w, int n) {
    uint32_t off = 0, data = 0; int skipping = 0, nest = 0;
    struct { int start; uint32_t left; } loop = { -1, 0 };
    for (int i = 0; i + 1 < n; i += 2) {
        uint32_t a = w[i], y = w[i + 1], op = a >> 28, x = a & 0x0FFFFFFF;
        if (op == 0xE && (uint64_t)(y + 7) / 8 * 2 > (uint64_t)(n - (i + 2))) break;      /* a patch longer than the code: stop */
        if (skipping) {
            if (op >= 3 && op <= 10) nest++;
            else if (op == 13 && (x >> 24) == 0) { if (nest) nest--; else skipping = 0; }
            else if (op == 13 && (x >> 24) == 2) { skipping = 0; nest = 0; loop.start = -1; off = 0; data = 0; }
            else if (op == 14) i += (y + 7) / 8 * 2;
            continue;
        }
        switch (op) {
        case 0: w32(x + off, y); break;
        case 1: w16(x + off, y); break;
        case 2: w8(x + off, y); break;
        case 3: if (!(y > m32(x))) skipping = 1; break;
        case 4: if (!(y < m32(x))) skipping = 1; break;
        case 5: if (!(y == m32(x))) skipping = 1; break;
        case 6: if (!(y != m32(x))) skipping = 1; break;
        case 7: case 8: case 9: case 10: {
            uint32_t v = m16(x) & ~(y >> 16), c = y & 0xFFFF; int ok = op == 7 ? c > v : op == 8 ? c < v : op == 9 ? c == v : c != v;
            if (!ok) skipping = 1; break; }
        case 11: off = m32(x + off); if (!ptr_ok(off)) { skipping = 1; off = 0; } break;          /* a bad pointer: skip to the D0 / D2 (the Action Replay would write through it into random memory) */
        case 12: loop.start = i; loop.left = y; break;
        case 13:
            switch (x >> 24) {
            case 0: break;                                                       /* end if */
            case 1: case 2: if (loop.start >= 0 && loop.left-- > 0) i = loop.start; else if (x >> 24 == 2) { loop.start = -1; off = 0; data = 0; } break;
            case 3: off = y; break;
            case 4: data += y; break;
            case 5: data = y; break;
            case 6: w32(y + off, data); off += 4; break;                          /* store data at [Y + offset], offset moves on */
            case 7: w16(y + off, data); off += 2; break;
            case 8: w8(y + off, data); off += 1; break;
            case 9: data = m32(y + off); break;                                   /* load data from [Y + offset] */
            case 10: data = m16(y + off); break;
            case 11: data = m8(y + off); break;
            case 12: off += y; break;
            default: break;
            }
            break;
        case 14: { uint32_t dst = x + off; const uint8_t *src = (const uint8_t *)&w[i + 2]; for (uint32_t k = 0; k < y; k++) w8(dst + k, src[k]); i += (y + 7) / 8 * 2; break; }
        case 15: { uint32_t src = off, dst = x; if (y > 0x400000) y = 0x400000; for (uint32_t k = 0; k < y; k++) w8(dst + k, m8(src + k)); break; }
        }
        if (skipping) nest = 0;
    }
}

/* A code that rewrites the game's program code (experience multipliers, ...) or the DS hardware (backlight) cannot work: the game is recompiled
   from its program code, so changing the code in memory changes nothing. Such codes are marked and never run. */
static void classify(Cheat *c, uint32_t code_end) {
    /* the experience / AP multipliers: "if [code] == original then write the new instruction half": the new instruction is `add rX, rX, r0, lsl #n` */
    if (c->nwords >= 4 && (c->words[0] >> 28) == 5 && (c->words[2] >> 28) == 1) {
        uint32_t a = c->words[0] & 0x0FFFFFFF, v = c->words[3] & 0xFFFF;                       /* the addresses differ between the EU and USA builds, the instruction words do not */
        int h = c->words[1] == 0xE19110B7 ? 0 : c->words[1] == 0xE59120C4 ? 1 : -1;
        if (h >= 0 && (c->words[2] & 0x0FFFFFFF) == a + 4) { c->hook = h; c->hook_shift = (v >> 7) & 31; return; }
    }
    for (int i = 0; i + 1 < c->nwords; i += 2) {
        uint32_t a = c->words[i], op = a >> 28, x = a & 0x0FFFFFFF;
        if (op == 14 || op == 15) c->unsupported = 1;
        if (op <= 10 && x >= 0x02000000 && x < code_end) c->unsupported = 1;                                                    /* writes / compares in program code */
        if (op <= 2 && (x >> 24) != 2) c->unsupported = 1;                                                                        /* writes outside main RAM */
        if (op == 14) i += (c->words[i + 1] + 7) / 8 * 2;
    }
}
void cheats_classify_all(void) {
    uint32_t code_end = 0x02000000 + rd_u32(ram + 0x3FFE00 + 0x2C);                                              /* ARM9 program size from the ROM header */
    data_lo = 0x02000000 + 0x4000;                                                                                  /* (below that: the program's start) */
    for (int i = 0; i < g_ncheats; i++) if (!g_cheats[i].folder) {
        Cheat *c = &g_cheats[i]; classify(c, code_end);
        const char *t[2] = { c->name, c->note };
        for (int k = 0; k < 2; k++) if (t[k] && (ci_has(t[k], "warning") || ci_has(t[k], "own risk") || ci_has(t[k], "freeze") || ci_has(t[k], "crash") || ci_has(t[k], "glitch"))) c->risky = 1;
    }
}
/* Never while the game writes its save: the codes then wait until the save is complete, so a save never holds half old, half cheated data. */
void cheats_apply(void) {
    cheat_shift[0] = cheat_shift[1] = cheat_shift[2] = 0;
    for (int i = 0; i < g_ncheats; i++) if (g_cheats[i].on && g_cheats[i].hook >= 0) cheat_shift[g_cheats[i].hook] = g_cheats[i].hook_shift;
    if (rt_eeprom_idle_frames() < 2) return;
    for (int i = 0; i < g_ncheats; i++) if (g_cheats[i].on && g_cheats[i].words && !g_cheats[i].unsupported && g_cheats[i].hook < 0) run_code(g_cheats[i].words, g_cheats[i].nwords);
}

/* Language (European release): the game keeps its language in one byte of its option block (0x0209F7E3: 1 English, 2 French, 3 German, 4 Italian,
   5 Spanish). Shortly after the start our setting is written there (loading a save writes it too: rt_save_language); later a change made by the
   game itself is taken over as the new setting. Never written while the game runs otherwise: its texts are loaded per language. Returns the language. */
int cheats_language_tick(int language) {
    static int primed, waited, last; uint8_t *b = ram + 0x9F7E3;
    if (memcmp(ram + 0x3FFE00 + 0xC, "BRPP", 4)) return language;
    if (!primed) { if (++waited >= 40) { *b = (uint8_t)language; last = language; primed = 1; } return language; }
    if (*b != last && *b >= 1 && *b <= 5) { last = *b; return *b; }
    return language;
}
