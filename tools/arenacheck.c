/* arenacheck - validate GTADATA/arenas.ini against the city maps.
 *
 *   arenacheck check   <arenas.ini> <gtadata-dir>
 *       Per arena: rect size, every start's and crate's ground type and
 *       layer, and a flood fill from the first start over walkable blocks
 *       inside the rect. Prints "ALL OK" and exits 0 only if every arena
 *       passes.
 *   arenacheck groundmap <map.cmp> <out.ppm> [scale]
 *       One pixel (scaled) per block, coloured by the ground of the lowest
 *       walkable layer: road grey, pavement light, field green, building
 *       brown, water blue, air black. For choosing arenas.
 *   arenacheck marks <arenas.ini> <name>
 *       Prints rect, starts and crates of one arena as plain lines
 *       (for the preview script).
 *
 * The rules are the game's own, linked from native/gta_map.c:
 *   - walkable = gta_map_ground_type() in road/pavement/field (2..4), the
 *     same test gta_player.c's walkable_at() makes;
 *   - "ground level" = the LOWEST walkable layer of the column, which is
 *     where gta_player_init() puts a person placed on that block;
 *   - moving between neighbouring blocks follows resolve_layer_moving() in
 *     gta_player.c: up a ramp in its ascent direction, down onto a ramp
 *     from its high end, else same layer, else one down, else one up.
 *
 * The rect is treated as HALF-OPEN for the fill (bx0 <= x < bx1) and every
 * start/crate must lie strictly inside that, so the arena is valid whether
 * the game reads bx1/by1 as inclusive or exclusive. Size = bx1 - bx0, as in
 * the plan's example (52..80 = 28).
 *
 * Portable C89, host only. Licence: MIT (ours).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "../native/gta_map.h"

#define MAX_ARENAS 32
#define MAX_PTS    16

typedef struct { int x, y, a; char what[16]; int respawn; } pt;
typedef struct {
    char name[32];
    int city;
    int x0, y0, x1, y1;
    pt start[MAX_PTS]; int ns;
    pt crate[MAX_PTS]; int nc;
    int cars, peds;
    int line;
    int bad_syntax;
} arena;

static arena A[MAX_ARENAS];
static int NA;

static int walkable(const gta_map *m, int x, int y, int z)
{
    int g = gta_map_ground_type(m, x, y, z);
    return g >= 2 && g <= 4;
}

static int lowest_walkable(const gta_map *m, int x, int y)
{
    int z;
    for (z = 0; z < GTA_MAP_LAYERS; z++)
        if (walkable(m, x, y, z)) return z;
    return -1;
}

/* resolve_layer_moving() from gta_player.c, block granularity. */
static int step_layer(const gta_map *m, int fx, int fy, int fz,
                      int bx, int by)
{
    int dir = gta_map_step_dir((long)(bx - fx), (long)(by - fy));
    int up = gta_map_slope_up_dir(m, fx, fy, fz);
    if (up >= 0 && up == dir && walkable(m, bx, by, fz + 1)) return fz + 1;
    up = gta_map_slope_up_dir(m, bx, by, fz - 1);
    if (up >= 0 && ((up + 128) & 255) == dir && walkable(m, bx, by, fz - 1))
        return fz - 1;
    if (walkable(m, bx, by, fz))     return fz;
    if (walkable(m, bx, by, fz - 1)) return fz - 1;
    if (walkable(m, bx, by, fz + 1)) return fz + 1;
    return -1;
}

static const char *gname(int g)
{
    static const char *n[8] = { "air", "water", "road", "pavement", "field",
                                "building", "g6", "g7" };
    return n[g & 7];
}

static char *trim(char *s)
{
    char *e;
    while (*s && isspace((unsigned char)*s)) s++;
    e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
    return s;
}

static int load_ini(const char *path)
{
    FILE *f = fopen(path, "r");
    char buf[256];
    int ln = 0;
    arena *cur = 0;
    if (!f) { fprintf(stderr, "cannot open %s\n", path); return 1; }
    while (fgets(buf, sizeof buf, f)) {
        char *s, *c;
        ln++;
        c = strchr(buf, ';');
        if (c) *c = 0;
        s = trim(buf);
        if (!*s) continue;
        if (*s == '[') {
            char *e = strchr(s, ']');
            if (!e || NA >= MAX_ARENAS) { fclose(f); return 1; }
            *e = 0;
            cur = &A[NA++];
            memset(cur, 0, sizeof *cur);
            strncpy(cur->name, s + 1, sizeof cur->name - 1);
            cur->line = ln;
            cur->cars = cur->peds = -1;
            continue;
        }
        if (!cur) { fprintf(stderr, "line %d outside a section\n", ln); continue; }
        if (strncmp(s, "city ", 5) == 0) {
            cur->city = atoi(s + 5);
        } else if (strncmp(s, "rect ", 5) == 0) {
            if (sscanf(s + 5, "%d %d %d %d", &cur->x0, &cur->y0,
                       &cur->x1, &cur->y1) != 4) cur->bad_syntax = ln;
        } else if (strncmp(s, "start ", 6) == 0) {
            pt *p = &cur->start[cur->ns < MAX_PTS ? cur->ns : MAX_PTS - 1];
            if (sscanf(s + 6, "%d %d %d", &p->x, &p->y, &p->a) != 3)
                cur->bad_syntax = ln;
            if (cur->ns < MAX_PTS) cur->ns++;
        } else if (strncmp(s, "crate ", 6) == 0) {
            pt *p = &cur->crate[cur->nc < MAX_PTS ? cur->nc : MAX_PTS - 1];
            if (sscanf(s + 6, "%d %d %15s %d", &p->x, &p->y, p->what,
                       &p->respawn) != 4)
                cur->bad_syntax = ln;
            if (cur->nc < MAX_PTS) cur->nc++;
        } else if (strncmp(s, "cars ", 5) == 0) {
            cur->cars = atoi(s + 5);
        } else if (strncmp(s, "peds ", 5) == 0) {
            cur->peds = atoi(s + 5);
        } else {
            fprintf(stderr, "line %d: unknown key '%s'\n", ln, s);
            cur->bad_syntax = ln;
        }
    }
    fclose(f);
    return 0;
}

static const char *city_map(int c)
{
    return c == 1 ? "nyc.cmp" : c == 2 ? "sanb.cmp" : c == 3 ? "miami.cmp" : 0;
}

/* visited[z][y][x] over the whole map, simple and small (384 KB). */
static unsigned char seen[GTA_MAP_LAYERS][GTA_MAP_DIM][GTA_MAP_DIM];
static short qx[GTA_MAP_DIM * GTA_MAP_DIM * GTA_MAP_LAYERS];
static short qy[GTA_MAP_DIM * GTA_MAP_DIM * GTA_MAP_LAYERS];
static unsigned char qz[GTA_MAP_DIM * GTA_MAP_DIM * GTA_MAP_LAYERS];

static long flood(const gta_map *m, const arena *a, int sx, int sy, int sz)
{
    static const int dx[4] = { 0, 0, -1, 1 }, dy[4] = { -1, 1, 0, 0 };
    long head = 0, tail = 0, n = 0;
    memset(seen, 0, sizeof seen);
    seen[sz][sy][sx] = 1;
    qx[tail] = (short)sx; qy[tail] = (short)sy; qz[tail] = (unsigned char)sz; tail++;
    while (head < tail) {
        int x = qx[head], y = qy[head], z = qz[head], i;
        head++; n++;
        for (i = 0; i < 4; i++) {
            int nx = x + dx[i], ny = y + dy[i], nz;
            if (nx < a->x0 || nx >= a->x1 || ny < a->y0 || ny >= a->y1)
                continue;
            nz = step_layer(m, x, y, z, nx, ny);
            if (nz < 0 || seen[nz][ny][nx]) continue;
            seen[nz][ny][nx] = 1;
            qx[tail] = (short)nx; qy[tail] = (short)ny; qz[tail] = (unsigned char)nz;
            tail++;
        }
    }
    return n;
}

static int valid_what(const char *w)
{
    return !strcmp(w, "1") || !strcmp(w, "2") || !strcmp(w, "3") ||
           !strcmp(w, "4") || !strcmp(w, "armour") || !strcmp(w, "health");
}

/* One point: ground type of its lowest walkable layer, and reachability. */
static int check_point(const gta_map *m, const arena *a, const char *kind,
                       int idx, int x, int y, int need_fill)
{
    int z, ok = 1;
    const char *why = "";
    if (x <= a->x0 || x >= a->x1 - 1 || y <= a->y0 || y >= a->y1 - 1) {
        ok = 0; why = " OUTSIDE/ON-EDGE";
    }
    z = lowest_walkable(m, x, y);
    if (z < 0) {
        int zz, g = 0;
        for (zz = 0; zz < GTA_MAP_LAYERS; zz++) {
            int gg = gta_map_ground_type(m, x, y, zz);
            if (gg) g = gg;
        }
        printf("    %-5s %d (%3d,%3d)  no walkable layer (top ground %s)  BAD\n",
               kind, idx, x, y, gname(g));
        return 0;
    }
    if (need_fill && !seen[z][y][x]) { ok = 0; why = " UNREACHABLE"; }
    printf("    %-5s %d (%3d,%3d)  z=%d %-8s %s%s\n", kind, idx, x, y, z,
           gname(gta_map_ground_type(m, x, y, z)),
           need_fill ? (seen[z][y][x] ? "reachable" : "") : "",
           ok ? "  ok" : why);
    return ok;
}

static int cmd_check(const char *ini, const char *dir)
{
    int i, all = 1;
    char path[512];
    gta_map maps[4];
    int loaded[4] = { 0, 0, 0, 0 };

    if (load_ini(ini)) return 2;
    printf("arenacheck: %d arenas in %s\n", NA, ini);

    for (i = 0; i < NA; i++) {
        arena *a = &A[i];
        const gta_map *m;
        int ok = 1, k, sz, w, h;
        long reach;
        printf("\n[%s] city %d  rect %d %d %d %d", a->name, a->city,
               a->x0, a->y0, a->x1, a->y1);
        w = a->x1 - a->x0; h = a->y1 - a->y0;
        printf("  size %dx%d\n", w, h);
        if (a->bad_syntax) { printf("  syntax error near line %d\n", a->bad_syntax); ok = 0; }
        if (!city_map(a->city)) { printf("  bad city\n"); all = 0; continue; }
        if (!loaded[a->city]) {
            if (strlen(dir) > sizeof path - 16) return 2;
            strcpy(path, dir);
            strcat(path, "/");
            strcat(path, city_map(a->city));
            if (gta_map_load(path, &maps[a->city]) != 0) {
                printf("  cannot load %s\n", path); all = 0; continue;
            }
            loaded[a->city] = 1;
        }
        m = &maps[a->city];
        if (w < 20 || w > 32 || h < 20 || h > 32) { printf("  size out of 20..32  BAD\n"); ok = 0; }
        if (a->x0 < 0 || a->y0 < 0 || a->x1 > GTA_MAP_DIM || a->y1 > GTA_MAP_DIM) {
            printf("  rect off the map  BAD\n"); all = 0; continue;
        }
        if (a->ns < 4 || a->ns > 8) { printf("  %d starts, need 4..8  BAD\n", a->ns); ok = 0; }
        if (a->nc < 5 || a->nc > 10) { printf("  %d crates, need 5..10  BAD\n", a->nc); ok = 0; }
        if (a->cars < 0 || a->peds < 0) { printf("  cars/peds missing  BAD\n"); ok = 0; }
        for (k = 0; k < a->ns; k++)
            if (a->start[k].a < 0 || a->start[k].a > 255) {
                printf("  start %d facing %d out of 0..255  BAD\n", k, a->start[k].a); ok = 0;
            }
        for (k = 0; k < a->nc; k++) {
            if (!valid_what(a->crate[k].what)) {
                printf("  crate %d kind '%s' invalid  BAD\n", k, a->crate[k].what); ok = 0;
            }
            if (a->crate[k].respawn <= 0) {
                printf("  crate %d respawn %d  BAD\n", k, a->crate[k].respawn); ok = 0;
            }
        }
        if (a->ns == 0) { all = 0; continue; }

        sz = lowest_walkable(m, a->start[0].x, a->start[0].y);
        if (sz < 0) {
            printf("  first start not walkable, no fill  BAD\n");
            ok = 0;
            for (k = 0; k < a->ns; k++)
                check_point(m, a, "start", k, a->start[k].x, a->start[k].y, 0);
            for (k = 0; k < a->nc; k++)
                check_point(m, a, "crate", k, a->crate[k].x, a->crate[k].y, 0);
        } else {
            long walk = 0;
            int x, y, z;
            reach = flood(m, a, a->start[0].x, a->start[0].y, sz);
            for (y = a->y0; y < a->y1; y++)
                for (x = a->x0; x < a->x1; x++)
                    for (z = 0; z < GTA_MAP_LAYERS; z++)
                        if (walkable(m, x, y, z)) walk++;
            printf("  flood from start 0 (z=%d): %ld of %ld walkable cells reached\n",
                   sz, reach, walk);
            for (k = 0; k < a->ns; k++)
                if (!check_point(m, a, "start", k, a->start[k].x, a->start[k].y, 1)) ok = 0;
            for (k = 0; k < a->nc; k++)
                if (!check_point(m, a, "crate", k, a->crate[k].x, a->crate[k].y, 1)) ok = 0;
            {
                /* buildings inside: something to go round */
                long bld = 0;
                for (y = a->y0; y < a->y1; y++)
                    for (x = a->x0; x < a->x1; x++)
                        if (lowest_walkable(m, x, y) < 0) bld++;
                printf("  blocks with no ground-level floor (buildings/water): %ld of %d\n",
                       bld, w * h);
                if (bld == 0) { printf("  nothing to go round  BAD\n"); ok = 0; }
            }
        }
        printf("  cars %d peds %d\n", a->cars, a->peds);
        printf("  => %s\n", ok ? "OK" : "FAIL");
        if (!ok) all = 0;
    }
    for (i = 1; i < 4; i++) if (loaded[i]) gta_map_free(&maps[i]);
    printf("\n%s (%d arenas)\n", all && NA == 9 ? "ALL OK" : "NOT OK", NA);
    return all && NA == 9 ? 0 : 1;
}

static int cmd_groundmap(const char *mp, const char *out, int scale)
{
    gta_map m;
    FILE *f;
    int x, y, sx, sy;
    if (gta_map_load(mp, &m) != 0) return 1;
    f = fopen(out, "wb");
    if (!f) return 1;
    fprintf(f, "P6\n%d %d\n255\n", GTA_MAP_DIM * scale, GTA_MAP_DIM * scale);
    for (y = 0; y < GTA_MAP_DIM; y++)
        for (sy = 0; sy < scale; sy++)
            for (x = 0; x < GTA_MAP_DIM; x++) {
                unsigned char c[3] = { 0, 0, 0 };
                int z = lowest_walkable(&m, x, y), g = 0, zz;
                if (z >= 0) g = gta_map_ground_type(&m, x, y, z);
                else
                    for (zz = 0; zz < GTA_MAP_LAYERS; zz++) {
                        int gg = gta_map_ground_type(&m, x, y, zz);
                        if (gg) g = gg;
                    }
                switch (g) {
                case 1: c[0] = 30;  c[1] = 60;  c[2] = 200; break;
                case 2: c[0] = 90;  c[1] = 90;  c[2] = 90;  break;
                case 3: c[0] = 190; c[1] = 190; c[2] = 170; break;
                case 4: c[0] = 60;  c[1] = 160; c[2] = 60;  break;
                case 5: c[0] = 130; c[1] = 70;  c[2] = 40;  break;
                }
                /* higher street layers brighter red tint */
                if (z > 2) { c[0] = (unsigned char)(c[0] + (255 - c[0]) / 2); }
                for (sx = 0; sx < scale; sx++) fwrite(c, 1, 3, f);
            }
    fclose(f);
    gta_map_free(&m);
    return 0;
}

static int cmd_marks(const char *ini, const char *name)
{
    int i, k;
    if (load_ini(ini)) return 2;
    for (i = 0; i < NA; i++) {
        arena *a = &A[i];
        if (strcmp(a->name, name)) continue;
        printf("city %d\nrect %d %d %d %d\n", a->city, a->x0, a->y0, a->x1, a->y1);
        for (k = 0; k < a->ns; k++)
            printf("start %d %d %d\n", a->start[k].x, a->start[k].y, a->start[k].a);
        for (k = 0; k < a->nc; k++)
            printf("crate %d %d %s\n", a->crate[k].x, a->crate[k].y, a->crate[k].what);
        return 0;
    }
    return 1;
}

/* ASCII dump of a window: lowest-walkable layer per block, for picking. */
static int cmd_ascii(const char *mp, int x0, int y0, int x1, int y1)
{
    gta_map m;
    int x, y;
    if (gta_map_load(mp, &m) != 0) return 1;
    printf("     ");
    for (x = x0; x < x1; x++) printf("%d", (x / 10) % 10);
    printf("\n     ");
    for (x = x0; x < x1; x++) printf("%d", x % 10);
    printf("\n");
    for (y = y0; y < y1; y++) {
        printf("%4d ", y);
        for (x = x0; x < x1; x++) {
            int z = lowest_walkable(&m, x, y), g, ch;
            if (z < 0) {
                int zz; g = 0;
                for (zz = 0; zz < GTA_MAP_LAYERS; zz++) {
                    int gg = gta_map_ground_type(&m, x, y, zz);
                    if (gg) g = gg;
                }
                ch = g == 1 ? '~' : g == 5 ? '#' : ' ';
            } else {
                g = gta_map_ground_type(&m, x, y, z);
                ch = g == 2 ? (z == 2 ? 'r' : '0' + z) : g == 3 ? (z == 2 ? '.' : 'a' + z) : (z == 2 ? ',' : 'A' + z);
                if (gta_map_slope_up_dir(&m, x, y, z) >= 0) ch = '/';
            }
            putchar(ch);
        }
        putchar('\n');
    }
    gta_map_free(&m);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc >= 4 && !strcmp(argv[1], "check"))
        return cmd_check(argv[2], argv[3]);
    if (argc >= 4 && !strcmp(argv[1], "groundmap"))
        return cmd_groundmap(argv[2], argv[3], argc >= 5 ? atoi(argv[4]) : 3);
    if (argc >= 4 && !strcmp(argv[1], "marks"))
        return cmd_marks(argv[2], argv[3]);
    if (argc >= 7 && !strcmp(argv[1], "ascii"))
        return cmd_ascii(argv[2], atoi(argv[3]), atoi(argv[4]),
                         atoi(argv[5]), atoi(argv[6]));
    fprintf(stderr,
        "usage: arenacheck check <arenas.ini> <gtadata-dir>\n"
        "       arenacheck groundmap <map.cmp> <out.ppm> [scale]\n"
        "       arenacheck marks <arenas.ini> <name>\n"
        "       arenacheck ascii <map.cmp> x0 y0 x1 y1\n"
        "  ascii legend: r road z2, . pavement z2, , field z2, digit = road on\n"
        "  that layer, a+z pavement on layer z, A+z field, / ramp, # building,\n"
        "  ~ water, blank air\n");
    return 2;
}
