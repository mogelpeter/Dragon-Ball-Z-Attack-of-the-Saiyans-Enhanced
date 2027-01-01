/* Transformations of mods. A form is one more special attack of Goku (line 8 of skill_goku) that powers up as Kaio-ken does, with values, a scene
   and colours of its own. The game does the rest itself: turns, changed values, the exhaustion afterwards, leaving the fight.
   Which form a fighter is in stands in a byte of the fighter the game never uses, so snapshots hold it. GPL-3.0-or-later. */
#include "forms.h"
#include "hooks.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GOKU 1
#define F_ID 0x28                           /* u16: the character */
#define F_FORM 0x185                        /* u8, unused by the game: palette of the form + 1, 0 = none */
#define F_SKILLS 0x22C                      /* u8 each: level of the skill, 0 = not learned */
#define F_AT 0x34                           /* where it stands; effects that stay with it point here */
#define FLAMES_GAUGE 0x80D4003u             /* effects: the gauge is full */
#define FLAMES_KAIOKEN 0x80D4004u           /* powered up */
#define OWN_SKILLS 7                        /* the game's skills per character; the line behind them is ours */

typedef struct { int on, like, needs, level, palette; } Form;
static Form form;                           /* set by the mods at the start, never while the game runs */

int forms_read(char *text, int use, char *err, size_t errn) {
    Form f = { 1, 0, 0, 1, 0 }; int line = 1, n = 0;
#define FAIL(...) do { int k_ = snprintf(err, errn, "line %d: ", line); if (k_ > 0 && (size_t)k_ < errn) snprintf(err + k_, errn - (size_t)k_, __VA_ARGS__); return -1; } while (0)
    for (char *p = text; *p; line++) {
        char *e = p + strcspn(p, "\n"), *next = *e ? e + 1 : e; *e = 0;
        char *h = strchr(p, '#'), key[24], rest[4]; if (h) *h = 0;
        int a, b, k;
        if (p[strspn(p, " \t\r")] == 0) { p = next; continue; }
        if (*p == '[') { if (++n > 1) FAIL("only one form is possible so far"); p = next; continue; }
        if (!n) FAIL("[name of the form] must come first");
        if (sscanf(p, " needs = skill %d level %d %3s", &a, &b, rest) == 2) {
            if (a < 1 || a > OWN_SKILLS || b < 1 || b > 5) FAIL("skill 1 to %d and level 1 to 5 expected", OWN_SKILLS);
            f.needs = a; f.level = b;
        } else if ((k = sscanf(p, " %23[a-z] = %d %3s", key, &a, rest)) == 2) {
            if (!strcmp(key, "like")) { if (a < 6 || a > OWN_SKILLS) FAIL("like: a special attack, 6 or 7"); f.like = a; }
            else if (!strcmp(key, "palette")) { if (a < 1 || a > 15) FAIL("palette: 1 to 15"); f.palette = a; }
            else FAIL("like, needs or palette expected, not %s", key);
        } else FAIL("like = 6, needs = skill 6 level 5 or palette = 2 expected");
        p = next;
    }
    if (!n) FAIL("there is no form in it");
    if (!f.like || !f.needs || !f.palette) FAIL("like, needs and palette must all be there");
    if (use) form = f;
    return n;
#undef FAIL
}

unsigned forms_hash(unsigned h) {
    if (!form.on) return h;
    const int v[4] = { form.like, form.needs, form.level, form.palette };
    for (int i = 0; i < 4; i++) h = (h ^ (unsigned)v[i]) * 16777619u;
    return h;
}

/* The list of special attacks gets our line when the skill it needs is good enough. Its level is set here each time: 1 or 0. */
uint32_t rt_hook_specials_listed(Cpu *c) {
    uint32_t end = c->r[13] + 0x10, own = RD32(c->r[13] + 0x7C);
    if (!form.on || RD32(end) != OWN_SKILLS || RD16(c->r[4] + F_ID) != GOKU) return 0;
    int can = (int)RD8(own + F_SKILLS + (uint32_t)form.needs - 1) >= form.level;
    WR8(own + F_SKILLS + OWN_SKILLS, can);
    if (can) WR32(end, OWN_SKILLS + 1);
    return 0;
}
/* The game refuses Kaio-ken while powered up; the same goes for a form. */
uint32_t rt_hook_special_chosen(Cpu *c) { if (form.on && c->r[0] == OWN_SKILLS) c->r[0] = 5; return 0; }
/* The game's table of looks has seven skills per character. */
uint32_t rt_hook_skill_looks(Cpu *c) { if (form.on && c->r[0] == GOKU && c->r[1] == OWN_SKILLS) c->r[1] = (uint32_t)form.like - 1; return 0; }
/* A skill of Goku works: from now on it is this form, or none (Kaio-ken). Only powering up asks for the colours. */
uint32_t rt_hook_skill_works(Cpu *c) {
    uint32_t f = c->r[11], skill = RD32(c->r[13] + 8);
    if (!form.on || RD16(f + F_ID) != GOKU) return 0;
    if (skill == OWN_SKILLS) WR8(f + F_FORM, form.palette + 1); else if (skill == 5) WR8(f + F_FORM, 0);
    return 0;
}
uint32_t rt_hook_figure_colours(Cpu *c) {
    if (!form.on || RD16(c->r[0] + F_ID) != GOKU) return 0;
    uint32_t v = RD8(c->r[0] + F_FORM);
    if (c->r[2] == 1 && v == (uint32_t)form.palette + 1) c->r[2] = (uint32_t)form.palette;
    else if (c->r[2] == 0) WR8(c->r[0] + F_FORM, 0);
    return 0;
}
/* The red flames of a full gauge and of Kaio-ken would hide the colours of a form: it has none (the game takes 0 for "no effect"). */
uint32_t rt_hook_effect_starts(Cpu *c) {
    uint32_t f = c->r[1] - F_AT;
    if (!form.on || (c->r[0] != FLAMES_GAUGE && c->r[0] != FLAMES_KAIOKEN) || !c->r[1] || RD16(f + F_ID) != GOKU || RD8(f + F_FORM) != (uint32_t)form.palette + 1) return 0;
    c->r[0] = 0; return c->r[14];
}
