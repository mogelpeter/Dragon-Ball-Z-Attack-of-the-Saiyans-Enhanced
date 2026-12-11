/* Mods: replace files of the game's ROM file system with files from <game>/mods/<folder>/data/, at the card level.
   The NDS file system has a name table (FNT: folders and names -> file ids) and an allocation table (FAT: per file id the start and end
   address on the card). A replaced file gets a new place past the end of the ROM file and its FAT entry is changed; card reads of the FAT
   and of those places are answered from memory. The game sees an ordinary card. GPL-3.0-or-later. */
#include "mods.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <strings.h>
#define _strnicmp strncasecmp
#define _stricmp strcasecmp
#endif

ModInfo g_mods[MODS_MAX];
int g_nmods;
static char mods_dir[700];

/* ---- the ROM's file system ---- */
static uint32_t fat_off, fat_size, nfiles_rom;
static uint8_t *fat;                     /* patched copy of the FAT */
static char **fpath;                     /* file id -> "btl/res/win.imp" */
typedef struct { uint32_t addr, size; uint8_t *data; int owner; } Repl;
static Repl *repl; static int nrepl;     /* one per replaced file id (index = position, file id in repl_id) */
static uint32_t *repl_id;
static int active;

static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static void fnt_walk(const uint8_t *fnt, uint32_t fsz, unsigned dir, const char *prefix, int depth) {
    if (depth > 32 || (dir & 0xFFF) * 8 + 8 > fsz) return;
    const uint8_t *e = fnt + (dir & 0xFFF) * 8; uint32_t off = rd32(e); unsigned id = rd16(e + 4);
    while (off < fsz) {
        unsigned b = fnt[off++]; if (!b) break;
        unsigned len = b & 0x7F; if (off + len > fsz) break;
        char path[512]; snprintf(path, sizeof path, "%s%.*s", prefix, (int)len, (const char *)fnt + off); off += len;
        if (b & 0x80) { if (off + 2 > fsz) break; unsigned sub = rd16(fnt + off); off += 2; strncat(path, "/", sizeof path - strlen(path) - 1); fnt_walk(fnt, fsz, sub, path, depth + 1); }
        else { if (id < nfiles_rom && !fpath[id]) { fpath[id] = malloc(strlen(path) + 1); if (fpath[id]) strcpy(fpath[id], path); } id++; }
    }
}

static int fs_read(FILE *rom) {
    if (fat) return 1;
    uint8_t h[0x50]; fseek(rom, 0, SEEK_SET); if (fread(h, 1, sizeof h, rom) != sizeof h) return 0;
    uint32_t fnt_off = rd32(h + 0x40), fnt_size = rd32(h + 0x44); fat_off = rd32(h + 0x48); fat_size = rd32(h + 0x4C);
    if (!fnt_size || !fat_size || fnt_size > 0x400000 || fat_size > 0x100000) return 0;
    uint8_t *fnt = malloc(fnt_size); fat = malloc(fat_size);
    if (!fnt || !fat) { free(fnt); free(fat); fat = NULL; return 0; }
    fseek(rom, (long)fnt_off, SEEK_SET); int ok = fread(fnt, 1, fnt_size, rom) == fnt_size;
    fseek(rom, (long)fat_off, SEEK_SET); ok &= fread(fat, 1, fat_size, rom) == fat_size;
    if (!ok) { free(fnt); free(fat); fat = NULL; return 0; }
    nfiles_rom = fat_size / 8; fpath = calloc(nfiles_rom, sizeof *fpath);
    if (fpath) fnt_walk(fnt, fnt_size, 0xF000, "", 0);
    free(fnt); return fpath != NULL;
}
static int fs_lookup(const char *path) {
    for (uint32_t i = 0; i < nfiles_rom; i++) if (fpath[i]) {
        const char *a = fpath[i], *b = path; while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b)) a++, b++;   /* Windows folders do not keep the case reliably */
        if (!*a && !*b) return (int)i;
    }
    return -1;
}

/* ---- mod.ini ---- */
static char *trim(char *s) {
    while (*s == ' ' || *s == '\t') s++;
    char *e = s + strlen(s); while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
    return s;
}
static void ver_parse(const char *s, int v[3]) { v[0] = v[1] = v[2] = 0; for (int i = 0; i < 3 && *s; i++) { v[i] = atoi(s); while (*s && *s != '.') s++; if (*s) s++; } }
static int ver_cmp(const char *a, const char *b) { int x[3], y[3]; ver_parse(a, x); ver_parse(b, y); for (int i = 0; i < 3; i++) if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1; return 0; }
static int in_list(const char *list, const char *word) {           /* word in a ';' / ',' separated list (case ignored) */
    size_t n = strlen(word);
    for (const char *p = list; *p; ) {
        while (*p == ';' || *p == ',' || *p == ' ') p++;
        const char *q = p; while (*q && *q != ';' && *q != ',') q++;
        const char *e = q; while (e > p && e[-1] == ' ') e--;
        if ((size_t)(e - p) == n && !_strnicmp(p, word, n)) return 1;
        p = q;
    }
    return 0;
}

static void read_ini(ModInfo *m, const char *path, const char *game_code, const char *version) {
    snprintf(m->name, sizeof m->name, "%s", m->folder); m->ok = 1;
    FILE *f = fopen(path, "r");
    if (!f) { m->ok = 0; snprintf(m->problem, sizeof m->problem, "It has no mod.ini."); return; }
    char line[600];
    while (fgets(line, sizeof line, f)) {
        char *t = trim(line); if (!*t || *t == '#' || *t == ';' || *t == '[') continue;
        char *eq = strchr(t, '='); if (!eq) continue;
        *eq = 0; char *k = trim(t), *v = trim(eq + 1);
        if (!_stricmp(k, "name")) snprintf(m->name, sizeof m->name, "%s", v);
        else if (!_stricmp(k, "version")) snprintf(m->version, sizeof m->version, "%s", v);
        else if (!_stricmp(k, "author")) snprintf(m->author, sizeof m->author, "%s", v);
        else if (!_stricmp(k, "game")) snprintf(m->game, sizeof m->game, "%s", v);
        else if (!_stricmp(k, "needs")) snprintf(m->needs, sizeof m->needs, "%s", v);
        else if (!_stricmp(k, "priority")) m->priority = atoi(v);
        else if (!_stricmp(k, "description")) { size_t n = strlen(m->desc); snprintf(m->desc + n, sizeof m->desc - n, "%s%s", n ? " " : "", v); }
    }
    fclose(f);
    if (m->game[0] && !in_list(m->game, "any")) {                   /* BRPP / EU / Europe, BRPE / USA / US */
        int eu = !strcmp(game_code, "BRPP");
        int fits = in_list(m->game, game_code) || (eu ? in_list(m->game, "EU") || in_list(m->game, "Europe") : in_list(m->game, "USA") || in_list(m->game, "US"));
        if (!fits) { m->ok = 0; snprintf(m->problem, sizeof m->problem, "It is made for the %s release, this game is the %s release.", m->game, eu ? "European (BRPP)" : "USA (BRPE)"); }
    }
    if (m->ok && m->needs[0] && version && ver_cmp(version, m->needs) < 0) { m->ok = 0; snprintf(m->problem, sizeof m->problem, "It needs version %s of this game or newer (this is %s). Update the game first.", m->needs, version); }
}

static int mod_order(const void *a, const void *b) {
    const ModInfo *x = a, *y = b;
    if (x->priority != y->priority) return x->priority < y->priority ? -1 : 1;
    return _stricmp(x->folder, y->folder);
}

/* ---- folders ---- */
typedef void (*walk_fn)(const char *full, const char *rel, void *ud);
static void walk(const char *dir, const char *rel, int depth, int files, walk_fn fn, void *ud) {
    if (depth > 16) return;
#ifdef _WIN32
    char pat[1024]; snprintf(pat, sizeof pat, "%s/*", dir);
    WIN32_FIND_DATAA d; HANDLE h = FindFirstFileA(pat, &d); if (h == INVALID_HANDLE_VALUE) return;
    do {
        const char *n = d.cFileName; if (n[0] == '.') continue;
        int isdir = (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
    DIR *dd = opendir(dir); if (!dd) return; struct dirent *de;
    while ((de = readdir(dd))) {
        const char *n = de->d_name; if (n[0] == '.') continue;
        char fp[1024]; snprintf(fp, sizeof fp, "%s/%s", dir, n); struct stat st; if (stat(fp, &st)) continue; int isdir = S_ISDIR(st.st_mode);
#endif
        char full[1024], r[600]; snprintf(full, sizeof full, "%s/%s", dir, n); snprintf(r, sizeof r, "%s%s%s", rel, *rel ? "/" : "", n);
        if (!files) { if (isdir) fn(full, r, ud); }
        else if (isdir) walk(full, r, depth + 1, files, fn, ud);
        else fn(full, r, ud);
#ifdef _WIN32
    } while (FindNextFileA(h, &d));
    FindClose(h);
#else
    }
    closedir(dd);
#endif
}

static const char *scan_code, *scan_ver, *scan_off;
static void scan_one(const char *full, const char *rel, void *ud) {
    (void)ud; if (g_nmods >= MODS_MAX) return;
    ModInfo *m = &g_mods[g_nmods++]; memset(m, 0, sizeof *m);
    snprintf(m->folder, sizeof m->folder, "%s", rel);
    char ini[1100]; snprintf(ini, sizeof ini, "%s/mod.ini", full);
    read_ini(m, ini, scan_code, scan_ver);
    m->enabled = !in_list(scan_off, m->folder);
}
int rt_mods_scan(const char *dir, const char *game_code, const char *version, const char *off) {
    g_nmods = 0; snprintf(mods_dir, sizeof mods_dir, "%s", dir);
    scan_code = game_code; scan_ver = version; scan_off = off ? off : "";
    walk(dir, "", 0, 0, scan_one, NULL);
    qsort(g_mods, g_nmods, sizeof *g_mods, mod_order);
    return g_nmods;
}

/* ---- applying ---- */
static uint32_t next_addr; static size_t total_bytes;
static int cur_mod, cur_load;
static Repl *repl_for(uint32_t id) { for (int i = 0; i < nrepl; i++) if (repl_id[i] == id) return &repl[i]; return NULL; }
static void add_file(const char *full, const char *rel, void *ud) {
    (void)ud; ModInfo *m = &g_mods[cur_mod];
    int id = fs_lookup(rel);
    if (id < 0) { m->nnew++; return; }
    m->nfiles++;
    if (!cur_load) return;
    FILE *f = fopen(full, "rb"); if (!f) return;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    if (sz < 0 || sz > 0x2000000 || total_bytes + (size_t)sz > 0x20000000u) { fclose(f); if (!m->problem[0]) snprintf(m->problem, sizeof m->problem, "A file is too big: %s", rel); return; }
    uint8_t *data = malloc(sz ? (size_t)sz : 1); if (!data) { fclose(f); return; }
    if (fread(data, 1, (size_t)sz, f) != (size_t)sz) { fclose(f); free(data); return; }
    fclose(f);
    Repl *r = repl_for((uint32_t)id);
    if (r) { g_mods[r->owner].lost++; free(r->data); total_bytes -= r->size; }
    else {
        Repl *nr = realloc(repl, (nrepl + 1) * sizeof *repl); uint32_t *ni = realloc(repl_id, (nrepl + 1) * sizeof *repl_id);
        if (!nr || !ni) { free(data); if (nr) repl = nr; if (ni) repl_id = ni; return; }
        repl = nr; repl_id = ni; r = &repl[nrepl]; repl_id[nrepl++] = (uint32_t)id;
    }
    r->addr = next_addr; r->size = (uint32_t)sz; r->data = data; r->owner = cur_mod;
    next_addr = (next_addr + (uint32_t)sz + 0x1FF) & ~0x1FFu; total_bytes += (size_t)sz;
    memcpy(fat + id * 8, &r->addr, 4); uint32_t end = r->addr + r->size; memcpy(fat + id * 8 + 4, &end, 4);
}
int rt_mods_apply(FILE *rom) {
    if (!rom || !g_nmods) return 0;
    if (!fs_read(rom)) { fprintf(stderr, "mods: the ROM's file table cannot be read\n"); return 0; }
    fseek(rom, 0, SEEK_END); long rs = ftell(rom); fseek(rom, 0, SEEK_SET);
    next_addr = ((uint32_t)rs + 0xFFFFu) & ~0xFFFFu;                 /* mod files live past the end of the ROM file */
    for (int i = 0; i < g_nmods; i++) {
        ModInfo *m = &g_mods[i]; m->nfiles = m->nnew = m->lost = 0;
        char d[1000]; snprintf(d, sizeof d, "%s/%s/data", mods_dir, m->folder);
        cur_mod = i; cur_load = m->enabled && m->ok;
        walk(d, "", 0, 1, add_file, NULL);
        m->loaded = cur_load && m->nfiles > 0;
        if (m->ok && !m->nfiles && !m->problem[0]) snprintf(m->problem, sizeof m->problem, m->nnew ? "None of its files is a file of the game (check the paths under data/)." : "Its data folder is empty.");
        if (m->loaded) active++;
        fprintf(stderr, "mods: %s \"%s\" %s: %d files of the game, %d not in the game%s%s\n", m->folder, m->name, m->loaded ? "loaded" : !m->enabled ? "off" : "not loaded",
                m->nfiles, m->nnew, m->problem[0] ? " - " : "", m->problem);
    }
    return nrepl;
}
int rt_mods_active(void) { return active; }
uint32_t rt_mods_fingerprint(void) {             /* FNV-1a of the patched file table and every replaced file's bytes (worked out once) */
    static int done; static uint32_t h;
    if (done) return h;
    done = 1; if (!nrepl) return h = 0;
    h = 2166136261u;
    for (uint32_t i = 0; i < fat_size; i++) h = (h ^ fat[i]) * 16777619u;
    for (int i = 0; i < nrepl; i++) for (uint32_t k = 0; k < repl[i].size; k++) h = (h ^ repl[i].data[k]) * 16777619u;
    if (!h) h = 1;
    return h;
}

void rt_mods_overlay(uint32_t addr, uint8_t *buf, uint32_t len) {
    if (!nrepl) return;
    uint64_t a0 = addr, a1 = (uint64_t)addr + len;
    if (a1 > fat_off && a0 < (uint64_t)fat_off + fat_size) {
        uint64_t s = a0 > fat_off ? a0 : fat_off, e = a1 < (uint64_t)fat_off + fat_size ? a1 : (uint64_t)fat_off + fat_size;
        memcpy(buf + (s - a0), fat + (s - fat_off), (size_t)(e - s));
    }
    for (int i = 0; i < nrepl; i++) {
        const Repl *r = &repl[i]; uint64_t r0 = r->addr, r1 = (uint64_t)r->addr + r->size;
        if (a1 <= r0 || a0 >= r1) continue;
        uint64_t s = a0 > r0 ? a0 : r0, e = a1 < r1 ? a1 : r1;
        memcpy(buf + (s - a0), r->data + (s - r0), (size_t)(e - s));
    }
}
