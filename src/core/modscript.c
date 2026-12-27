/* Script mods (modscript.h): reads a script file of the game into its parts, translates the mod's functions to the game's bytecode and writes the
   file again. Code is only ever added behind the game's own: "before" and "replace" turn the function's entry in the label list to the new code,
   so nothing of the original moves and several mods can change the same function.

   A script file: "SB  ", flags, the places of six sections (code, global variables, texts, labels, game functions, name). Every section starts with
   the place of its content (from the section's start) and a number. The bytecode is a stack machine; numbers in it are big-endian.
   GPL-3.0-or-later. */
#include "modscript.h"
#include "modtables.h"
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { char *name; uint32_t pc; } Label;
typedef struct { char *lib, *fn; } Import;
typedef struct { char *name; int at; } Var;                    /* a named global variable of this mod */
typedef struct { int ind, no; char *s; } Line;
typedef struct { char *name; int line; int at; } Mark;         /* L1: and goto L1 */
typedef struct { int is_loop; uint32_t top; int first; } Loop; /* break: the entries of brk[] from first on */

typedef struct {
    jmp_buf fail; char *err; size_t errn; void **mem; int nmem, cmem, no, code;
    uint32_t flags, start; uint8_t rest[32]; uint8_t *tail; size_t ntail;
    uint8_t *c; int nc, cc; uint32_t *g; int ng, cg; char **t; int nt, ct; Label *l; int nl, cl; Import *im; int ni, ci; Var *v; int nv, cv;
    Line *ln; int nln, cln, at;
    Mark *mk; int nmk, cmk; Mark *go; int ngo, cgo; int *brk; int nbrk, cbrk; Loop loop[32]; int nloop;
    const char *p; const char *self; int orig, left;               /* the rest of the line; the function being replaced; the label of its old code */
    const uint8_t *a9; size_t n9; int depth;
} S;

static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

static _Noreturn void die(S *s, const char *f, ...) {
    va_list a; va_start(a, f); int n = s->no ? snprintf(s->err, s->errn, "line %d: ", s->no) : 0; vsnprintf(s->err + n, s->errn - n, f, a); va_end(a);
    longjmp(s->fail, 1);
}
static void *mem(S *s, size_t n) {
    if (s->nmem == s->cmem) { int c = s->cmem * 2 + 64; void **m = realloc(s->mem, c * sizeof *m); if (!m) die(s, "not enough memory"); s->mem = m; s->cmem = c; }
    void *p = calloc(1, n ? n : 1); if (!p) die(s, "not enough memory"); return s->mem[s->nmem++] = p;
}
static char *dup(S *s, const char *t, size_t n) { char *r = mem(s, n + 1); memcpy(r, t, n); return r; }
#define ROOM(s, a, n, cap) do { if ((n) == (cap)) { int nc_ = (cap) * 2 + 32; void *q_ = mem(s, (size_t)nc_ * sizeof *(a)); if (n) memcpy(q_, a, (size_t)(n) * sizeof *(a)); (a) = q_; (cap) = nc_; } } while (0)

/* ---- the file ---- */
static const uint8_t *section(S *s, const uint8_t *d, size_t n, int k, size_t item, uint32_t *cnt) {
    uint32_t o = rd32(d + 8 + 4 * k); *cnt = 0; if (!o) return NULL;
    if (o > n || n - o < 8) die(s, "the script is damaged");
    uint32_t b = rd32(d + o), c = rd32(d + o + 4); if (b > n - o || (item && c > (n - o - b) / item)) die(s, "the script is damaged");
    *cnt = c; return d + o + b;
}
static char *name_at(S *s, const uint8_t *d, size_t n, const uint8_t *base, uint32_t o) {
    size_t a = (size_t)(base - d); if (o >= n - a) die(s, "the script is damaged");
    const uint8_t *e = memchr(base + o, 0, n - a - o); if (!e) die(s, "the script is damaged"); return dup(s, (const char *)base + o, (size_t)(e - base) - o);
}
static void file_read(S *s, const uint8_t *d, size_t n) {
    if (n < 0x40 || memcmp(d, "SB  ", 4)) die(s, "not a script");
    s->flags = rd32(d + 4); memcpy(s->rest, d + 0x20, 32); uint32_t c, o = rd32(d + 8);
    const uint8_t *b = section(s, d, n, 0, 0, &s->start); if (!b || n - o < 12) die(s, "the script is damaged");
    s->nc = (int)rd32(d + o + 8); if (s->nc < 0 || (size_t)s->nc > n - (size_t)(b - d)) die(s, "the script is damaged");
    s->cc = s->nc + 256; s->c = mem(s, s->cc); memcpy(s->c, b, s->nc);
    b = section(s, d, n, 1, 4, &c); for (uint32_t i = 0; i < c; i++) { ROOM(s, s->g, s->ng, s->cg); s->g[s->ng++] = rd32(b + 4 * i); }
    b = section(s, d, n, 2, 4, &c); for (uint32_t i = 0; i < c; i++) { ROOM(s, s->t, s->nt, s->ct); s->t[s->nt++] = name_at(s, d, n, b + 4 * (size_t)c, rd32(b + 4 * i)); }
    b = section(s, d, n, 3, 8, &c); for (uint32_t i = 0; i < c; i++) { ROOM(s, s->l, s->nl, s->cl); s->l[s->nl++] = (Label){ name_at(s, d, n, b, rd32(b + 8 * i)), rd32(b + 8 * i + 4) }; }
    b = section(s, d, n, 4, 4, &c); for (uint32_t i = 0; i < c; i++) { uint32_t w = rd32(b + 4 * i); ROOM(s, s->im, s->ni, s->ci); s->im[s->ni++] = (Import){ name_at(s, d, n, b + 4 * (size_t)c, w >> 16), name_at(s, d, n, b + 4 * (size_t)c, w & 0xFFFF) }; }
    if ((o = rd32(d + 28))) {                                      /* the last section goes over as it is */
        size_t e = n; for (int k = 0; k < 5; k++) { uint32_t x = rd32(d + 8 + 4 * k); if (x > o && x < e) e = x; }
        if (o > n) die(s, "the script is damaged"); s->ntail = e - o; s->tail = mem(s, s->ntail); memcpy(s->tail, d + o, s->ntail);
    }
}
typedef struct { uint8_t *d; size_t n; } Out;
static uint32_t put_name(Out *o, const char *t) { size_t l = strlen(t) + 1; if (o->d) memcpy(o->d + o->n, t, l); o->n += l; return (uint32_t)(o->n - l); }
static void put32(Out *o, uint32_t v) { if (o->d) wr32(o->d + o->n, v); o->n += 4; }
static void set32(Out *o, size_t at, uint32_t v) { if (o->d) wr32(o->d + at, v); }
static size_t file_write(S *s, uint8_t *d) {                       /* d NULL: only the size */
    Out o = { d, 0x40 }; if (d) { memcpy(d, "SB  ", 4); wr32(d + 4, s->flags); memcpy(d + 0x20, s->rest, 32); }
#define SECTION(k) do { o.n = (o.n + 3) & ~(size_t)3; set32(&o, 8 + 4 * (k), (uint32_t)o.n); } while (0)
    SECTION(0); put32(&o, 12); put32(&o, s->start); put32(&o, (uint32_t)s->nc); if (d) memcpy(d + o.n, s->c, s->nc); o.n += s->nc;
    SECTION(1); put32(&o, 8); put32(&o, (uint32_t)s->ng); for (int i = 0; i < s->ng; i++) put32(&o, s->g[i]);
    SECTION(2); put32(&o, 8); put32(&o, (uint32_t)s->nt); size_t w = o.n, b; o.n += 4 * (size_t)s->nt; b = o.n;
    for (int i = 0; i < s->nt; i++) set32(&o, w + 4 * i, put_name(&o, s->t[i]) - (uint32_t)b);
    SECTION(3); put32(&o, 8); put32(&o, (uint32_t)s->nl); w = o.n; o.n += 8 * (size_t)s->nl;
    for (int i = 0; i < s->nl; i++) { set32(&o, w + 8 * i, put_name(&o, s->l[i].name) - (uint32_t)w); set32(&o, w + 8 * i + 4, s->l[i].pc); }
    SECTION(4); put32(&o, 8); put32(&o, (uint32_t)s->ni); w = o.n; o.n += 4 * (size_t)s->ni; b = o.n; uint32_t *lib = mem(s, 4 * (size_t)s->ni);
    for (int i = 0; i < s->ni; i++) { int k = 0; while (strcmp(s->im[k].lib, s->im[i].lib)) k++; lib[i] = k < i ? lib[k] : put_name(&o, s->im[i].lib) - (uint32_t)b; }
    for (int i = 0; i < s->ni; i++) { uint32_t f = put_name(&o, s->im[i].fn) - (uint32_t)b; if (f > 0xFFFF) die(s, "too many functions of the game"); set32(&o, w + 4 * i, lib[i] << 16 | f); }
    if (s->ntail) { SECTION(5); if (d) memcpy(d + o.n, s->tail, s->ntail); o.n += s->ntail; }
    return (o.n + 3) & ~(size_t)3;
}

/* ---- the functions scripts can call: the program has a list per library, {name, code, least number of arguments} until a 0; a pair of
   words (library name, list) stands where it is given to the script machine ---- */
static const char *a9str(S *s, uint32_t a) {
    a -= 0x02000000u; if (a >= s->n9) return NULL; const char *t = (const char *)s->a9 + a; size_t k = 0;
    while (a + k < s->n9 && k < 40 && (t[k] == '_' || (t[k] >= '0' && t[k] <= '9') || (t[k] >= 'A' && t[k] <= 'Z') || (t[k] >= 'a' && t[k] <= 'z'))) k++;
    return k && a + k < s->n9 && !t[k] ? t : NULL;
}
static int least_in(S *s, const char *lib, const char *fn) {       /* -1: the library has no such function, -2: no such library */
    int seen = 0;
    for (size_t i = 0; i + 8 <= s->n9; i += 4) {
        const char *l = a9str(s, rd32(s->a9 + i)); uint32_t at = rd32(s->a9 + i + 4) - 0x02000000u; if (!l || strcmp(l, lib) || (at & 3)) continue;
        for (int k = 0; (size_t)at + 12 <= s->n9 && k < 256; k++, at += 12) {
            const char *f = a9str(s, rd32(s->a9 + at)); uint32_t code = rd32(s->a9 + at + 4) - 0x02000000u, least = rd32(s->a9 + at + 8);
            if (!f || code >= s->n9 || least > 64) break; seen = 1; if (!strcmp(f, fn)) return (int)least;
        }
    }
    return seen ? -1 : -2;
}
static int least_args(S *s, const char *lib, const char *fn) {     /* -1: no such function, -2: this program's lists were not found, nothing can be checked */
    int a = least_in(s, lib, fn); return a == -2 && least_in(s, "System", "GetFlag") >= 0 ? -1 : a;
}

/* ---- code ---- */
static void op1(S *s, int v) { if (s->nc >= 0x7F00) die(s, "the script gets too long"); ROOM(s, s->c, s->nc, s->cc); s->c[s->nc++] = (uint8_t)v; }
static void opn(S *s, int op, uint32_t v, int bytes) { op1(s, op); while (bytes--) op1(s, (int)(v >> (8 * bytes))); }
static void op12(S *s, int two, int one, int v) { if (v > 0xFFFF) die(s, "too many"); if (v < 256) opn(s, one, (uint32_t)v, 1); else opn(s, two, (uint32_t)v, 2); }
static void opw(S *s, int v) { for (int b = 24; b >= 0; b -= 8) op1(s, (int)((uint32_t)v >> b)); }
static void num(S *s, long long v) {
    if (v < -2147483648LL || v > 4294967295LL) die(s, "%lld does not fit into 32 bits", v);
    if (v >= -1 && v <= 8) op1(s, 0x17 + (int)v); else if (v >= -128 && v < 128) opn(s, 0x14, (uint32_t)v, 1); else if (v >= -32768 && v < 32768) opn(s, 0x15, (uint32_t)v, 2); else opn(s, 0x13, (uint32_t)v, 4);
}
static int jump(S *s, int op) { opn(s, op, 0, 2); return s->nc - 3; }
static void land(S *s, int at, int to) { int d = to - at; s->c[at + 1] = (uint8_t)(d >> 8); s->c[at + 2] = (uint8_t)d; if (to == s->nc) s->left = -1; }      /* somebody comes here: the end of the code can be reached */

static int text_no(S *s, const char *t) { for (int i = 0; i < s->nt; i++) if (!strcmp(s->t[i], t)) return i; ROOM(s, s->t, s->nt, s->ct); s->t[s->nt] = dup(s, t, strlen(t)); return s->nt++; }
static int label_no(S *s, const char *n) { for (int i = 0; i < s->nl; i++) if (!strcmp(s->l[i].name, n)) return i; return -1; }
static int need_label(S *s, const char *n) { int i = label_no(s, n); if (i < 0) die(s, "this script has no function %s", n); return i; }
static int import_no(S *s, const char *lib, const char *fn, int args) {
    int a = s->n9 ? least_args(s, lib, fn) : -2; if (a == -1) die(s, "the game has no function %s.%s", lib, fn); if (args < a) die(s, "%s.%s needs at least %d values, not %d", lib, fn, a, args);
    for (int i = 0; i < s->ni; i++) if (!strcmp(s->im[i].lib, lib) && !strcmp(s->im[i].fn, fn)) return i;
    ROOM(s, s->im, s->ni, s->ci); s->im[s->ni] = (Import){ dup(s, lib, strlen(lib)), dup(s, fn, strlen(fn)) }; return s->ni++;
}

/* ---- a line ---- */
static int letter(int c) { return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
static int digit(int c) { return c >= '0' && c <= '9'; }
static void blank(S *s) { while (*s->p == ' ') s->p++; }
static int eat(S *s, const char *w) {                              /* a sign or a word */
    blank(s); size_t n = strlen(w); if (strncmp(s->p, w, n) || (letter(w[0]) && (letter(s->p[n]) || digit(s->p[n]) || s->p[n] == '.'))) return 0; s->p += n; return 1;
}
static void want(S *s, const char *w) { if (!eat(s, w)) { if (*s->p) die(s, "\"%s\" is missing before: %.30s", w, s->p); die(s, "\"%s\" is missing at the end of the line", w); } }
static void line_end(S *s) { blank(s); if (*s->p) die(s, "cannot read this: %.40s", s->p); }
static char *word(S *s) { blank(s); const char *q = s->p; if (!letter(*q)) die(s, *q ? "a name is missing before: %.30s" : "a name is missing at the end of the line", q); while (letter(*q) || digit(*q)) q++; char *r = dup(s, s->p, (size_t)(q - s->p)); s->p = q; return r; }
static long long number(S *s) { char *e; blank(s); int m = *s->p == '-'; long long v = strtoll(s->p + m, &e, s->p[m] == '0' && (s->p[m + 1] | 32) == 'x' ? 16 : 10); if (!digit(s->p[m]) || letter(*e)) die(s, "a number is missing before: %.30s", s->p); s->p = e; return m ? -v : v; }
static int kind(S *s) {                                            /* :text, :label: what a variable holds (1 = a number) */
    static const char *const k[] = { ":t1", ":text", ":t3", ":label", ":t5" }; for (int i = 0; i < 5; i++) { size_t n = strlen(k[i]); if (!strncmp(s->p, k[i], n) && !letter(s->p[n]) && !digit(s->p[n])) { s->p += n; return i; } } return 0;
}
static int numbered(const char *w, const char *pre) { size_t n = strlen(pre); if (strncmp(w, pre, n) || !digit(w[n])) return -1; for (const char *q = w + n; *q; q++) if (!digit(*q)) return -1; return strlen(w) > n + 6 ? 999999 : atoi(w + n); }
static int global_no(S *s, const char *w) {                        /* g12 or a name given with var; -1 = neither */
    int g = numbered(w, "g"); if (g >= 0) { if (g >= s->ng) die(s, "there is no %s (this script has g0 to g%d; use var for one of your own)", w, s->ng - 1); return g; }
    for (int i = 0; i < s->nv; i++) if (!strcmp(s->v[i].name, w)) return s->v[i].at; return -1;
}
static void expr(S *s, int lvl);
static void place_no(S *s, int g) { if (g < 256) opn(s, 0x21, (uint32_t)g, 1); else opn(s, 0x20, (uint32_t)g, 2); }
static int place(S *s, const char *w) {                            /* the number of the global g[x], g12[x], name[x] on the stack; 0 = no such thing here */
    if (*s->p != '[') return 0; int all = !strcmp(w, "g"), g = all ? 0 : global_no(s, w); if (g < 0) return 0;
    s->p++; if (!all) opn(s, 0x20, (uint32_t)g, 2); expr(s, 0); want(s, "]"); if (!all) op1(s, 2); return 1;
}
static int values(S *s) { int n = 0; want(s, "("); if (eat(s, ")")) return 0; do { expr(s, 0); n++; } while (eat(s, ",")); want(s, ")"); return n; }
static void game_call(S *s, const char *lib) { s->p++; char *f = word(s); int n = values(s); if (n > 60) die(s, "too many values"); num(s, n); op12(s, 0x49, 0x4A, import_no(s, lib, f, n)); }
static void text(S *s) {
    const char *q = ++s->p; char *raw = mem(s, strlen(q) + 1), msg[120]; size_t n = 0;
    for (; *q != '"'; q++) { if (!*q) die(s, "the text has no end (\")"); if (*q == '\\' && q[1] == '"') q++; else if (*q == '\\' && q[1]) raw[n++] = *q++; raw[n++] = *q; }
    uint8_t *t = mem(s, n + 1); long g = mod_text(raw, n, t, msg, sizeof msg); if (g < 0) die(s, "%s", msg); s->p = q + 1;
    int i = text_no(s, (char *)t), k = kind(s); if (k == 2) op12(s, 0x27, 0x28, i); else op12(s, 0x25, 0x26, i);
}
static void value(S *s) {                                          /* "not" is for all up to the next and / or: not x == 5 */
    if (++s->depth > 100) die(s, "too many brackets"); blank(s); const char *q = s->p;
    if (*q == '"') text(s);
    else if (digit(*q)) num(s, number(s));
    else if (eat(s, "-")) { if (digit(*s->p)) { long long v = number(s); num(s, -v); } else { value(s); op1(s, 1); } }
    else if (eat(s, "not")) { expr(s, 2); op1(s, 0x17); op1(s, 0x0B); }
    else if (eat(s, "(")) { expr(s, 0); want(s, ")"); }
    else if (eat(s, "&")) { char *w = word(s); op12(s, 0x22, 0x23, need_label(s, w)); }
    else if (eat(s, "none")) op1(s, 0x24);
    else {
        char *w = word(s); int g;
        if (*s->p == '.') { game_call(s, w); op1(s, 0x4B); }
        else if (place(s, w)) op1(s, 0x4F + kind(s));
        else if ((g = numbered(w, "arg")) >= 0) { if (g > 63) die(s, "there is no %s", w); int k = kind(s); opn(s, 0x38 + k, (uint32_t)g, 1); }
        else if ((g = global_no(s, w)) >= 0) { int k = kind(s); op12(s, 0x29 + k, 0x2E + k, g); }
        else if (*s->p == '(') die(s, "%s(): only functions of the game (Library.Name) give a value", w);
        else die(s, "%s is not known (a function's name needs & before it)", w);
    }
    s->depth--;
}
static const struct { const char *sign; int lvl, op; } ops[] = {   /* longer signs first */
    { "||", 1, 0x11 }, { "&&", 2, 0x12 }, { "or", 1, 0x11 }, { "and", 2, 0x12 }, { "==", 5, 0x0B }, { "!=", 5, 0x10 }, { "<<", 7, 0x0A }, { ">>", 7, 0x09 }, { ">=", 6, 0x0E }, { "<=", 6, 0x0F },
    { ">", 6, 0x0C }, { "<", 6, 0x0D }, { "|", 3, 0x07 }, { "&", 4, 0x08 }, { "+", 8, 0x02 }, { "-", 8, 0x03 }, { "*", 9, 0x04 }, { "/", 9, 0x05 }, { "%", 9, 0x06 } };
static void expr(S *s, int lvl) {
    value(s);
    for (;;) {
        int i = 0, n = (int)(sizeof ops / sizeof *ops); const char *q = s->p; for (; i < n; i++) if (eat(s, ops[i].sign)) break;
        if (i == n) return; if (ops[i].lvl <= lvl) { s->p = q; return; }
        expr(s, ops[i].lvl); op1(s, ops[i].op);
    }
}

/* ---- lines ---- */
static int next_line(S *s) { if (s->at >= s->nln) return -1; return s->ln[s->at].ind; }
static void block(S *s, int ind);
static void inner(S *s, int ind) {                                 /* the lines that belong to the one before: further in */
    int i = next_line(s); if (i <= ind) die(s, "nothing belongs to this line (put its lines below it, further in)"); block(s, i);
}
static void head_end(S *s) { want(s, ":"); line_end(s); }
static int mark_no(S *s, const char *w) { for (int i = 0; i < s->nmk; i++) if (!strcmp(s->mk[i].name, w)) return i; return -1; }
static void goto_mark(S *s, int at) { char *w = word(s); ROOM(s, s->go, s->ngo, s->cgo); s->go[s->ngo++] = (Mark){ w, s->no, at }; }
static void loop_in(S *s, int is_loop, uint32_t top) { if (s->nloop == 32) die(s, "too many loops in each other"); s->loop[s->nloop++] = (Loop){ is_loop, top, s->nbrk }; }
static void loop_out(S *s) { Loop *l = &s->loop[--s->nloop]; while (s->nbrk > l->first) land(s, s->brk[--s->nbrk], s->nc); }

static void statement(S *s, int ind) {
    if (eat(s, "if")) {
        int out[64], n = 0, keep = s->nc; const char *q = s->p;
        if (eat(s, "not")) { value(s); if (eat(s, "goto")) { goto_mark(s, jump(s, 0x42)); line_end(s); return; } }
        s->nc = keep; s->p = q;
        for (;;) {                                                 /* if, elif ... */
            expr(s, 0);
            if (eat(s, ":")) { line_end(s); } else if (eat(s, "goto")) { goto_mark(s, jump(s, 0x43)); line_end(s); return; } else want(s, ":");
            int no = jump(s, 0x42); inner(s, ind);
            int more = next_line(s) == ind ? (s->p = s->ln[s->at].s, eat(s, "elif") ? 1 : eat(s, "else") ? 2 : 0) : 0;
            if (!more) { land(s, no, s->nc); break; }
            s->no = s->ln[s->at++].no; if (n == 64) die(s, "too many elif"); out[n++] = jump(s, 0x41); land(s, no, s->nc);
            if (more == 2) { head_end(s); inner(s, ind); break; }
        }
        while (n) land(s, out[--n], s->nc);
    } else if (eat(s, "while")) {
        int top = s->nc; expr(s, 0); head_end(s); int out = jump(s, 0x42); loop_in(s, 1, (uint32_t)top); inner(s, ind); land(s, jump(s, 0x41), top); land(s, out, s->nc); loop_out(s);
    } else if (eat(s, "switch")) {                                 /* the value, a jump to the table behind the cases, the cases, the table */
        expr(s, 0); head_end(s); int in = next_line(s), tab = jump(s, 0x41), n = 0, dflt = -1; struct { long long v; int at; } c[255]; if (in <= ind) die(s, "a switch needs its cases below it, further in");
        loop_in(s, 0, 0); s->left = -1;
        while (next_line(s) == in) {
            s->no = s->ln[s->at].no; s->p = s->ln[s->at++].s; int first = n, other = 0; want(s, "case");
            do {
                if (eat(s, "else")) { if (dflt >= 0) die(s, "case else is there twice"); other = 1; continue; }
                if (n == 255) die(s, "too many cases"); c[n].v = number(s); for (int k = 0; k < n; k++) if (c[k].v == c[n].v) die(s, "case %lld is there twice", c[n].v); n++;
            } while (eat(s, ","));
            want(s, ":"); int at = s->nc; if (eat(s, "nothing")) { line_end(s); at = 0; } else { line_end(s); inner(s, in); }      /* 0: behind the switch */
            for (int k = first; k < n; k++) c[k].at = at; if (other) dflt = at;
        }
        if (next_line(s) > ind) { s->no = s->ln[s->at].no; die(s, "case expected"); }
        if (s->left != s->nc && s->nc != tab + 3) { ROOM(s, s->brk, s->nbrk, s->cbrk); s->brk[s->nbrk++] = jump(s, 0x41); }     /* never into the table */
        land(s, tab, s->nc); int at = s->nc, end = at + 6 + 8 * n; op1(s, 0x62); op1(s, n); opw(s, (dflt > 0 ? dflt : end) - at);
        for (int i = 0; i < n; i++) { int k = 0, m = -1; for (; k < n; k++) if (c[k].at >= 0 && (m < 0 || c[k].v < c[m].v)) m = k; opw(s, (int)c[m].v); opw(s, (c[m].at ? c[m].at : end) - at); c[m].at = -1; }      /* the game searches them in order */
        loop_out(s);
    } else if (eat(s, "goto")) { goto_mark(s, jump(s, 0x41)); line_end(s); s->left = s->nc; }
    else if (eat(s, "break")) { line_end(s); if (!s->nloop) die(s, "break outside of a loop or switch"); ROOM(s, s->brk, s->nbrk, s->cbrk); s->brk[s->nbrk++] = jump(s, 0x41); s->left = s->nc; }
    else if (eat(s, "continue")) { line_end(s); int k = s->nloop - 1; while (k >= 0 && !s->loop[k].is_loop) k--; if (k < 0) die(s, "continue outside of a loop"); land(s, jump(s, 0x41), (int)s->loop[k].top); s->left = s->nc; }
    else if (eat(s, "return")) { blank(s); if (*s->p) { expr(s, 0); line_end(s); op1(s, 0x48); } else op1(s, 0x47); s->left = s->nc; }
    else if (eat(s, "end")) { line_end(s); op1(s, 0x59); s->left = s->nc; }
    else if (eat(s, "nothing")) line_end(s);
    else if (eat(s, "wait")) { expr(s, 0); line_end(s); op1(s, 0x5B); }
    else if (eat(s, "start")) { expr(s, 0); line_end(s); op1(s, 0x4C); }
    else if (eat(s, "stop")) { expr(s, 0); line_end(s); op1(s, 0x4D); }
    else {
        char *w = word(s); int g;
        if (*s->p == '.') { game_call(s, w); line_end(s); return; }
        if (*s->p == '(') {
            int l = !strcmp(w, "original") ? s->orig : need_label(s, w); if (l < 0) die(s, "original() is only there in \"replace\"");
            op1(s, 0x44); values(s); line_end(s); op12(s, 0x45, 0x46, l); return;
        }
        blank(s); if (*s->p == ':' && !s->p[1]) { if (mark_no(s, w) >= 0) die(s, "the mark %s is there twice", w); ROOM(s, s->mk, s->nmk, s->cmk); s->mk[s->nmk++] = (Mark){ w, s->no, s->nc }; s->p++; s->left = -1; return; }
        /* x = value, x += value: the value first, then the variable's number */
        const char *q = s->p; int keep = s->nc, idx = place(s, w), add; g = idx ? 0 : global_no(s, w); if (g < 0) { if (*q == '=' || ((*q == '+' || *q == '-') && q[1] == '=') || *q == '[') die(s, "there is no variable %s (make it with: var %s = 0)", w, w); die(s, "cannot read this: %s %.30s", w, q); }
        add = eat(s, "+=") ? 2 : eat(s, "-=") ? 3 : 0; if (!add) want(s, "="); const char *v = s->p; s->nc = keep;
        if (add) { if (idx) { s->p = q; place(s, w); op1(s, 0x4F); } else op12(s, 0x29, 0x2E, g); s->p = v; }
        blank(s); if (add && *s->p == '1' && !s->p[1]) { s->nc = keep; if (idx) { s->p = q; place(s, w); } else place_no(s, g); op1(s, add == 2 ? 0x5E : 0x60); return; }
        expr(s, 0); line_end(s); const char *e = s->p; if (add) op1(s, add);
        if (idx) { s->p = q; place(s, w); s->p = e; } else place_no(s, g);
        op1(s, 0x3D);
    }
}
static void block(S *s, int ind) {
    if (++s->depth > 60) die(s, "too many blocks in each other");
    while (next_line(s) >= ind) {
        Line *l = &s->ln[s->at]; s->no = l->no; if (l->ind > ind) die(s, "this line is too far in"); s->at++; s->p = l->s;
        if (eat(s, "else") || eat(s, "elif")) die(s, "else / elif without its if"); statement(s, ind);
    }
    s->depth--;
}
static void body(S *s) {                                           /* one function: its lines, then its marks */
    s->nmk = s->ngo = s->nbrk = s->nloop = 0; int i = next_line(s); if (i <= 0) die(s, "the function has no lines (put them below it, further in)");
    block(s, i); if (next_line(s) > 0) { s->no = s->ln[s->at].no; die(s, "this line is less far in than the function's first line"); }
}
static void marks(S *s) {
    for (int i = 0; i < s->ngo; i++) {
        Mark *g = &s->go[i]; int m = mark_no(s, g->name); if (m < 0) { s->no = g->line; die(s, "there is no mark %s:", g->name); }
        land(s, g->at, s->mk[m].at);
    }
}

/* the lines without remarks; the names of all functions are known before the first one is translated */
static void lines_read(S *s, const char *t, int no) {
    for (; *t; no++) {
        const char *e = t + strcspn(t, "\n"), *z = t, *q; int str = 0; while (z < e && *z == ' ') z++;
        s->no = no; if (z < e && *z == '\t') die(s, "use spaces, not tabs, at the start of a line");
        for (q = z; q < e && (str || *q != '#'); q++) { if (*q == '"') str = !str; else if (str && *q == '\\' && q + 1 < e) q++; }
        while (q > z && (q[-1] == ' ' || q[-1] == '\r' || q[-1] == '\t')) q--;
        if (q > z) { ROOM(s, s->ln, s->nln, s->cln); s->ln[s->nln++] = (Line){ (int)(z - t), no, dup(s, z, (size_t)(q - z)) }; }
        t = *e ? e + 1 : e;
    }
}
int ms_apply(const uint8_t *cur, size_t n, const char *t, int line, const uint8_t *arm9, size_t n9, uint8_t **out, size_t *out_n, int *parts, char *err, size_t errn) {
    S *s = calloc(1, sizeof *s); *out = NULL; *parts = 0; if (!s) { snprintf(err, errn, "not enough memory"); return MS_ERROR; }
    s->err = err; s->errn = errn; s->a9 = arm9; s->n9 = n9 & ~(size_t)3; int r = MS_ERROR;
    if (setjmp(s->fail)) { r = s->code; goto done; }
    if (cur) file_read(s, cur, n); else { s->flags = 0x10001; static const uint8_t none[12] = { 1, 0, 0, 0, 4 }; s->tail = mem(s, s->ntail = 16); memcpy(s->tail, none, 12); }
    lines_read(s, t, line);
    for (int i = 0; i < s->nln; i++) if (!s->ln[i].ind) {          /* new functions and variables */
        s->p = s->ln[i].s; s->no = s->ln[i].no;
        if (eat(s, "function")) { char *w = word(s); if (label_no(s, w) >= 0) die(s, "the script has a function %s already (use replace)", w); ROOM(s, s->l, s->nl, s->cl); s->l[s->nl++] = (Label){ w, 0 }; }
        else if (eat(s, "var")) {
            char *w = word(s); if (numbered(w, "g") >= 0 || numbered(w, "arg") >= 0 || !strcmp(w, "g") || global_no(s, w) >= 0) die(s, "%s cannot be the name of a new variable", w);
            int many = 1; if (eat(s, "[")) { many = (int)number(s); want(s, "]"); if (many < 1 || many > 4096) die(s, "1 to 4096 values"); }
            ROOM(s, s->v, s->nv, s->cv); s->v[s->nv++] = (Var){ w, s->ng };
            int k = 0; if (eat(s, "=")) do { if (k++ == many) die(s, "more values than the variable has"); long long v = number(s); if (v < -2147483648LL || v > 4294967295LL) die(s, "the number does not fit into 32 bits"); ROOM(s, s->g, s->ng, s->cg); s->g[s->ng++] = (uint32_t)v; } while (eat(s, ","));
            for (; k < many; k++) { ROOM(s, s->g, s->ng, s->cg); s->g[s->ng++] = 0; } line_end(s);
        }
    }
    while (s->at < s->nln) {
        Line *l = &s->ln[s->at++]; s->p = l->s; s->no = l->no; if (l->ind) die(s, "this line belongs to no function"); if (eat(s, "var")) continue;
        int what = eat(s, "before") ? 1 : eat(s, "replace") ? 2 : eat(s, "function") ? 3 : 0; if (!what) die(s, "before, replace, function or var expected, not: %.30s", l->s);
        char *w = word(s); head_end(s); int i = label_no(s, w); if (i < 0) { s->code = MS_NO_FUNCTION; die(s, "the script has no function %s", w); }
        uint32_t old = s->l[i].pc; int at = s->nc, is_main = !strcmp(w, "main"); s->orig = -1;
        if (what == 2) { char o[200]; for (int k = 1; snprintf(o, sizeof o, "%.150s~%d", w, k), label_no(s, o) >= 0; k++) {} s->orig = s->nl; ROOM(s, s->l, s->nl, s->cl); s->l[s->nl++] = (Label){ dup(s, o, strlen(o)), old }; }
        s->l[i].pc = (uint32_t)at; body(s);
        if (what == 1) land(s, jump(s, 0x41), (int)old); else op1(s, is_main ? 0x59 : 0x47);          /* main is a thread of its own: it has nowhere to return to */
        marks(s); if (is_main && (what == 3 || s->start == old)) s->start = (uint32_t)at; else if (what != 3 && s->start == old && label_no(s, "main") < 0) s->start = (uint32_t)at;
        ++*parts;
    }
    s->no = 0; if (!cur && label_no(s, "main") < 0) die(s, "a new script needs a function main");
    size_t len = file_write(s, NULL); if (!(*out = calloc(1, len))) die(s, "not enough memory"); file_write(s, *out); *out_n = len; r = MS_OK;
done:
    for (int i = 0; i < s->nmem; i++) free(s->mem[i]); free(s->mem); free(s);
    if (r != MS_OK) { free(*out); *out = NULL; } return r;
}
