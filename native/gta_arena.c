/* The arena - see gta_arena.h. MULTIPLAYER_PLAN.md section 2, phase M2.
 *
 * Licence: MIT (ours).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gta_arena.h"
#include "gta_player.h"     /* the ground types */
#include "gta_traffic.h"
#include "gta_peds.h"

int gta_arena_on;
int gta_arena_x0, gta_arena_y0, gta_arena_x1, gta_arena_y1;

static gta_arena g_arena;
static gta_nav  *g_nav;
static long      g_tick;

/* The nav byte of a cell outside: BUILDING, no road directions, no slope -
 * the same byte the grid holds for any wall of the city. */
#define ARENA_WALL ((unsigned char)(GTA_GROUND_BUILDING << 4))

#define ARENA_HZ 50         /* gta_main.c SIM_HZ */

const gta_arena *gta_arena_current(void)
{
    return gta_arena_on ? &g_arena : 0;
}

/* --- the file ------------------------------------------------------------ */

static char *skip_ws(char *s)
{
    while (*s == ' ' || *s == '\t') s++;
    return s;
}

static void cut_comment(char *s)
{
    char *c = strchr(s, ';');
    if (c) *c = 0;
    c = s + strlen(s);
    while (c > s && (c[-1] == '\n' || c[-1] == '\r' || c[-1] == ' ' ||
                     c[-1] == '\t'))
        *--c = 0;
}

static int crate_kind(const char *w, int *amount)
{
    *amount = 0;
    if (strcmp(w, "armour") == 0 || strcmp(w, "armor") == 0)
        return GTA_ARENA_ARMOUR;
    if (strcmp(w, "health") == 0) {
        *amount = GTA_ARENA_HEALTH_GIVE;
        return GTA_ARENA_HEALTH;
    }
    if (w[0] >= '1' && w[0] <= '4' && w[1] == 0)
        return w[0] - '0';
    return -1;
}

int gta_arena_load(const char *path, const char *name, gta_arena *a)
{
    FILE *f;
    char line[160];
    int in = 0, found = 0, have_rect = 0;

    memset(a, 0, sizeof *a);
    a->cars = a->peds = -1;
    f = fopen(path, "r");
    if (!f)
        return -1;
    while (fgets(line, (int)sizeof line, f)) {
        char *s;
        int p, q, r, t;
        char w[16];

        cut_comment(line);
        s = skip_ws(line);
        if (!*s)
            continue;
        if (*s == '[') {
            char *e = strchr(s, ']');
            if (in)
                break;                  /* the next arena: ours is done */
            if (!e)
                continue;
            *e = 0;
            s = skip_ws(s + 1);
            {
                char *z = s + strlen(s);
                while (z > s && (z[-1] == ' ' || z[-1] == '\t')) *--z = 0;
            }
            if (strcmp(s, name) == 0) {
                in = found = 1;
                strncpy(a->name, s, GTA_ARENA_NAME - 1);
            }
            continue;
        }
        if (!in)
            continue;
        if (sscanf(s, "city %d", &p) == 1) {
            a->city = p;
        } else if (sscanf(s, "rect %d %d %d %d", &p, &q, &r, &t) == 4) {
            if (p > r) { int k = p; p = r; r = k; }
            if (q > t) { int k = q; q = t; t = k; }
            if (p < 0) p = 0;
            if (q < 0) q = 0;
            if (r > GTA_MAP_DIM - 1) r = GTA_MAP_DIM - 1;
            if (t > GTA_MAP_DIM - 1) t = GTA_MAP_DIM - 1;
            a->x0 = p; a->y0 = q; a->x1 = r; a->y1 = t;
            have_rect = 1;
        } else if (sscanf(s, "start %d %d %d", &p, &q, &r) == 3) {
            if (a->n_starts < GTA_ARENA_MAX_STARTS) {
                a->start_x[a->n_starts] = p;
                a->start_y[a->n_starts] = q;
                a->start_face[a->n_starts] = r & 255;
                a->n_starts++;
            }
        } else if (sscanf(s, "crate %d %d %15s %d", &p, &q, w, &r) == 4) {
            int amount, kind = crate_kind(w, &amount);
            if (kind > 0 && a->n_crates < GTA_ARENA_MAX_CRATES) {
                gta_arena_crate *c = &a->crate[a->n_crates++];
                c->bx = p; c->by = q;
                c->kind = kind; c->amount = amount;
                c->respawn_s = r < 0 ? 0 : r;
                c->slot = -1;
                c->wait = 0;
            } else {
                printf("gta: arena - crate line not understood: %s\n", s);
            }
        } else if (sscanf(s, "cars %d", &p) == 1) {
            a->cars = p < 0 ? 0 : p;
        } else if (sscanf(s, "peds %d", &p) == 1) {
            a->peds = p < 0 ? 0 : p;
        }
    }
    fclose(f);
    if (!found)
        return -2;
    if (!have_rect)
        return -3;
    return 0;
}

/* --- the wall ------------------------------------------------------------ */

void gta_arena_apply_nav(const gta_arena *a, gta_nav *nav)
{
    int x, y, z;

    if (a != &g_arena)
        g_arena = *a;
    gta_arena_x0 = a->x0; gta_arena_y0 = a->y0;
    gta_arena_x1 = a->x1; gta_arena_y1 = a->y1;
    gta_arena_on = 1;
    g_nav = nav;
    if (!nav || !nav->b)
        return;
    for (z = 0; z < GTA_MAP_LAYERS; z++)
        for (y = 0; y < GTA_MAP_DIM; y++) {
            unsigned char *row = nav->b + (((long)z << 16) | ((long)y << 8));
            if (y < a->y0 || y > a->y1) {
                memset(row, ARENA_WALL, GTA_MAP_DIM);
                continue;
            }
            for (x = 0; x < a->x0; x++) row[x] = ARENA_WALL;
            for (x = a->x1 + 1; x < GTA_MAP_DIM; x++) row[x] = ARENA_WALL;
        }
}

void gta_arena_nav_fix(gta_nav *nav, int bx, int by, int bz)
{
    if (!GTA_ARENA_OUT(bx, by) || !nav || !nav->b)
        return;
    if (bx < 0 || by < 0 || bx >= GTA_MAP_DIM || by >= GTA_MAP_DIM ||
        bz < 0 || bz >= GTA_MAP_LAYERS)
        return;
    nav->b[((long)bz << 16) | ((long)by << 8) | bx] = ARENA_WALL;
}

/* --- the crates ---------------------------------------------------------- */

static const char *crate_name(int kind)
{
    switch (kind) {
    case 1: return "pistol";
    case 2: return "machine gun";
    case 3: return "rocket";
    case 4: return "flame";
    case GTA_ARENA_ARMOUR: return "armour";
    case GTA_ARENA_HEALTH: return "health";
    default: return "?";
    }
}

#define BLOCK_CENTRE(b)  ((((long)(b) * 32 + 16)) << 16)

/* Is the crate's slot still the crate it was given? Anything that empties
 * the pickup table (a level restart) makes the slot mean something else. */
static int slot_ours(const gta_pickups *pk, const gta_arena_crate *c)
{
    const gta_pickup *p;
    if (c->slot < 0 || c->slot >= pk->n)
        return 0;
    p = &pk->p[c->slot];
    return p->x == BLOCK_CENTRE(c->bx) && p->y == BLOCK_CENTRE(c->by) &&
           p->kind == c->kind;
}

static int crate_put(gta_pickups *pk, gta_arena_crate *c)
{
    if (slot_ours(pk, c)) {
        /* the same slot again: the table does not grow with every respawn */
        pk->p[c->slot].state = GTA_PICKUP_CRATE;
        return 1;
    }
    if (!gta_pickups_add_block(pk, g_nav, c->bx, c->by, c->kind, c->amount))
        return 0;
    c->slot = pk->n - 1;
    return 1;
}

void gta_arena_heal(int *health, int amount)
{
    if (amount <= 0)
        amount = GTA_ARENA_HEALTH_GIVE;
    *health += amount;
    if (*health > GTA_ARENA_HEALTH_MAX)
        *health = GTA_ARENA_HEALTH_MAX;
    printf("gta: arena - health crate +%d, health now %d\n", amount, *health);
    fflush(stdout);
}

/* --- starting it --------------------------------------------------------- */

int gta_arena_start(const char *ini_path, const char *name, gta_nav *nav,
                    gta_pickups *pk, void *traffic, void *peds,
                    int *sx, int *sy, int *sface)
{
    gta_arena a;
    int rc, i, gone_cars = 0, gone_peds = 0, put = 0;
    gta_traffic *tr = (gta_traffic *)traffic;
    gta_peds *ps = (gta_peds *)peds;

    rc = gta_arena_load(ini_path, name, &a);
    if (rc != 0) {
        printf("gta: arena - %s: %s\n", name,
               rc == -1 ? "no arenas.ini" :
               rc == -2 ? "no such arena" : "no rect line");
        printf("gta: arena - looked in %s\n", ini_path);
        fflush(stdout);
        return 0;
    }
    if (nav && nav->map && a.city > 0 && nav->map->style_number != a.city) {
        printf("gta: arena - %s is in city %d, this level is city %d\n",
               name, a.city, nav->map->style_number);
        fflush(stdout);
        return 0;
    }
    if (a.n_starts == 0) {
        /* no start given: the middle of the rectangle */
        a.start_x[0] = (a.x0 + a.x1) / 2;
        a.start_y[0] = (a.y0 + a.y1) / 2;
        a.start_face[0] = 0;
        a.n_starts = 1;
    }
    gta_arena_apply_nav(&a, nav);

    /* WHAT IS ALREADY OUTSIDE GOES: a car parked at the start, a patrol car
     * on its route - they would be standing inside a wall. */
    if (tr) {
        for (i = 0; i < tr->n; i++) {
            gta_car *c = &tr->cars[i];
            int bx = (int)(c->x >> 21), by = (int)(c->y >> 21);
            if (c->done || !GTA_ARENA_OUT(bx, by))
                continue;
            if (c->serial ? gta_traffic_remove_car(tr, c->serial) : 0)
                gone_cars++;
            else {
                c->mission = 0;
                c->done = 1;
                gone_cars++;
            }
        }
        if (g_arena.cars >= 0)
            tr->fleet_cap = g_arena.cars;
    }
    if (ps) {
        for (i = 0; i < GTA_MAX_PEDS; i++) {
            gta_ped *p = &ps->p[i];
            if (p->alive && GTA_ARENA_OUT((int)(p->x >> 21), (int)(p->y >> 21))) {
                p->alive = 0;
                gone_peds++;
            }
        }
        if (g_arena.peds >= 0)
            ps->crowd = g_arena.peds > GTA_PED_CROWD ? GTA_PED_CROWD
                      : g_arena.peds == 0 ? -1 : g_arena.peds;
    }
    if (pk) {
        /* the health crate's open item: the life crate's art (0x63) */
        if (pk->tiles)
            pk->spr_item[GTA_ARENA_HEALTH] =
                gta_tiles_object_sprite(pk->tiles, 0x63);
        for (i = 0; i < g_arena.n_crates; i++) {
            gta_arena_crate *c = &g_arena.crate[i];
            c->slot = -1;
            c->wait = 0;
            if (crate_put(pk, c)) {
                put++;
                printf("gta: arena - crate %d %s at (%d,%d), respawn %d s\n",
                       i, crate_name(c->kind), c->bx, c->by, c->respawn_s);
            } else {
                c->wait = -1;
                printf("gta: arena - crate %d at (%d,%d) could not be put "
                       "down (no floor, or a crate there already)\n",
                       i, c->bx, c->by);
            }
        }
    }
    g_tick = 0;

    printf("gta: arena %s ON - city %d, rect (%d,%d)-(%d,%d), %d starts, "
           "%d/%d crates, cars %d peds %d; retired %d cars %d peds outside\n",
           g_arena.name, g_arena.city, g_arena.x0, g_arena.y0, g_arena.x1,
           g_arena.y1, g_arena.n_starts, put, g_arena.n_crates,
           g_arena.cars, g_arena.peds, gone_cars, gone_peds);
    fflush(stdout);
    *sx = g_arena.start_x[0];
    *sy = g_arena.start_y[0];
    *sface = g_arena.start_face[0];
    return 1;
}

int gta_arena_cmd(const char *line, const char *dir, gta_nav *nav,
                  gta_pickups *pk, void *traffic, void *peds,
                  int *sx, int *sy, int *sface)
{
    char name[GTA_ARENA_NAME], path[160];
    if (strncmp(line, "arena ", 6) != 0)
        return 0;
    if (sscanf(line + 6, "%31s", name) != 1)
        return 0;
    /* by hand: snprintf is not C89 and sprintf is broken on this libc */
    if (strlen(dir) + 20 >= sizeof path)
        return 0;
    strcpy(path, dir);
    strcat(path, "GTADATA/arenas.ini");
    return gta_arena_start(path, name, nav, pk, traffic, peds, sx, sy, sface);
}

/* --- every tick ---------------------------------------------------------- */

void gta_arena_tick(gta_pickups *pk, long x, long y, int in_car)
{
    int i;

    if (!gta_arena_on)
        return;
    g_tick++;

    if (pk) {
        for (i = 0; i < g_arena.n_crates; i++) {
            gta_arena_crate *c = &g_arena.crate[i];
            if (c->wait < 0)
                continue;               /* gone for good */
            if (c->wait > 0) {
                if (--c->wait == 0) {
                    if (crate_put(pk, c))
                        printf("gta: arena - crate %d %s back at (%d,%d) "
                               "(tick %ld)\n", i, crate_name(c->kind),
                               c->bx, c->by, g_tick);
                    else
                        c->wait = ARENA_HZ;     /* blocked: try in a second */
                    fflush(stdout);
                }
                continue;
            }
            if (slot_ours(pk, c) && pk->p[c->slot].state != 0)
                continue;               /* still there, open or shut */
            if (c->respawn_s > 0) {
                c->wait = (long)c->respawn_s * ARENA_HZ;
                printf("gta: arena - crate %d %s taken at (%d,%d) (tick %ld), "
                       "back in %d s\n", i, crate_name(c->kind), c->bx, c->by,
                       g_tick, c->respawn_s);
            } else {
                c->wait = -1;
                printf("gta: arena - crate %d %s taken at (%d,%d), "
                       "it does not come back\n", i, crate_name(c->kind),
                       c->bx, c->by);
            }
            fflush(stdout);
        }
    }

    /* AT THE EDGE: once a second, where he is. Stopped means the same
     * number second after second, short of the wall. */
    if (g_tick % ARENA_HZ == 0) {
        int bx = (int)(x >> 21), by = (int)(y >> 21);
        if (bx <= g_arena.x0 || bx >= g_arena.x1 ||
            by <= g_arena.y0 || by >= g_arena.y1) {
            printf("gta: arena - at the edge %s: (%ld,%ld) px, block (%d,%d); "
                   "inside is x %d..%d px, y %d..%d px\n",
                   in_car ? "in a car" : "on foot", x >> 16, y >> 16, bx, by,
                   g_arena.x0 * 32, g_arena.x1 * 32 + 31,
                   g_arena.y0 * 32, g_arena.y1 * 32 + 31);
            fflush(stdout);
        }
    }
}

/* --- the camera ---------------------------------------------------------- */

void gta_arena_clamp_cam(long *cam_x, long *cam_y)
{
    long lo, hi;
    if (!gta_arena_on)
        return;
    lo = (long)gta_arena_x0 << 21;
    hi = (((long)gta_arena_x1 + 1) << 21) - 1;
    if (*cam_x < lo) *cam_x = lo;
    if (*cam_x > hi) *cam_x = hi;
    lo = (long)gta_arena_y0 << 21;
    hi = (((long)gta_arena_y1 + 1) << 21) - 1;
    if (*cam_y < lo) *cam_y = lo;
    if (*cam_y > hi) *cam_y = hi;
}

/* --- the dark outside ---------------------------------------------------- */

/* A NIGHT TINT: each colour at a little under half its brightness, blue
 * kept a touch higher, mapped to the nearest entry of the same palette.
 * Built once per palette; 256 x 256 compares, once. */
void gta_arena_build_shade(const unsigned char *pal, unsigned char lut[256])
{
    int i, j;
    for (i = 0; i < 256; i++) {
        long r = (long)pal[i * 3] * 7 / 16;
        long g = (long)pal[i * 3 + 1] * 7 / 16;
        long b = (long)pal[i * 3 + 2] * 9 / 16;
        long best = 0x7fffffffL;
        int bi = i;
        for (j = 0; j < 256; j++) {
            long dr = r - pal[j * 3], dg = g - pal[j * 3 + 1],
                 db = b - pal[j * 3 + 2];
            long d = dr * dr + dg * dg + db * db;
            if (d < best) { best = d; bi = j; }
        }
        lut[i] = (unsigned char)bi;
    }
}

void gta_arena_screen_rect(const gta_view *v, int g,
                           long *x0, long *y0, long *x1, long *y1)
{
    int cbx = (int)(v->cam_x >> 21), cby = (int)(v->cam_y >> 21);
    long d;
    if (g < 0) g = 0;
    if (g >= GTA_GRID_LEVELS) g = GTA_GRID_LEVELS - 1;
    /* the block deltas are clamped so delta * step stays inside 32 bits */
#define ARENA_CL(n) ((n) < -255 ? -255L : (n) > 255 ? 255L : (long)(n))
    d = ARENA_CL(gta_arena_x0 - cbx);
    *x0 = (v->ox[g] + d * v->step[g]) >> 16;
    d = ARENA_CL(gta_arena_x1 + 1 - cbx);
    *x1 = (v->ox[g] + d * v->step[g]) >> 16;
    d = ARENA_CL(gta_arena_y0 - cby);
    *y0 = (v->oy[g] + d * v->stepy[g]) >> 16;
    d = ARENA_CL(gta_arena_y1 + 1 - cby);
    *y1 = (v->oy[g] + d * v->stepy[g]) >> 16;
#undef ARENA_CL
}

static void shade_run(unsigned char *p, long n, const unsigned char *lut)
{
    while (n-- > 0) {
        *p = lut[*p];
        p++;
    }
}

void gta_arena_shade(gta_view *v, int layer)
{
    static unsigned char lut[256];
    static const unsigned char *lut_pal;
    long sx0, sy0, sx1, sy1;
    int y, w, h;

    if (!gta_arena_on || !v || !v->dst || !v->tiles)
        return;
    if (lut_pal != v->tiles->palette) {
        gta_arena_build_shade(v->tiles->palette, lut);
        lut_pal = v->tiles->palette;
    }
    w = v->dst_w;
    h = v->dst_h;
    gta_arena_screen_rect(v, layer, &sx0, &sy0, &sx1, &sy1);
    if (sx0 < 0) sx0 = 0;
    if (sx1 > w) sx1 = w;
    if (sy0 < 0) sy0 = 0;
    if (sy1 > h) sy1 = h;
    if (sx1 < sx0) sx1 = sx0;
    if (sy1 < sy0) sy1 = sy0;
    for (y = 0; y < h; y++) {
        unsigned char *row = v->dst + (long)y * v->dst_pitch;
        if (y < sy0 || y >= sy1) {
            shade_run(row, w, lut);
        } else {
            shade_run(row, sx0, lut);
            shade_run(row + sx1, w - sx1, lut);
        }
    }
}
