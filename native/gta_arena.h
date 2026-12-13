/* gta_arena.h - THE ARENA: a rectangle cut out of a real city.
 *
 * MULTIPLAYER_PLAN.md section 2, phase M2 (stream A). An arena is a rectangle
 * of blocks of an existing map, the places people start, and the crates that
 * lie about in it. Nothing is drawn or converted for it.
 *
 * THE FILE, GTADATA/arenas.ini - ours, plain text, only numbers:
 *
 *     [downtown]            ; a section per arena, the name is what `arena`
 *     city 1                ; 1 Liberty City, 2 San Andreas, 3 Vice City
 *     rect 52 60 80 88      ; bx0 by0 bx1 by1 - blocks, BOTH ENDS INSIDE
 *     start 56 64 0         ; up to 8: block x, y, facing (0 N, 64 E, ...)
 *     crate 60 70 2 30      ; block x, y, 1 pistol 2 MG 3 rocket 4 flame,
 *     crate 70 62 armour 45 ;   or `armour` / `health`, then respawn seconds
 *     crate 66 80 health 30
 *     cars 8                ; the traffic limit while the arena is on
 *     peds 8                ; the passer-by limit (at most GTA_PED_CROWD)
 *
 * `;` starts a comment anywhere on a line. Unknown keys are ignored.
 *
 * HOW THE EDGE IS A WALL - two places, no new geometry:
 *   1. the navigation grid (gta_nav.h) is rewritten once, at activation:
 *      every cell outside the rectangle, every layer, becomes BUILDING with
 *      no road directions. Cars, peds, bullets, the route finder and both
 *      spawners (traffic's road_layer, the peds' pavement test) read only
 *      that byte, so they all stop at the edge exactly as at a building;
 *   2. the walking player reads the MAP (gta_player.c ground_at), so that
 *      one lookup asks GTA_ARENA_OUT() first.
 * gta_nav_update() (a script CHANGE_BLOCK) calls gta_arena_nav_fix() so an
 * edited block outside cannot open a hole in the wall.
 *
 * Portable C89, no floats, no Amiga headers. Licence: MIT (ours).
 */
#ifndef GTA_ARENA_H
#define GTA_ARENA_H

#include "gta_nav.h"
#include "gta_render.h"
#include "gta_pickup.h"



#define GTA_ARENA_MAX_STARTS 8
#define GTA_ARENA_MAX_CRATES 32
#define GTA_ARENA_NAME       32

/* THE HEALTH CRATE'S KIND. 5 is the one number the original's POWERUP kinds
 * leave unused (1..4 weapons, 6..15 the rest), so no level script can make
 * one by accident. +50 health, capped at 100. */
#define GTA_ARENA_HEALTH       5
#define GTA_ARENA_HEALTH_GIVE  50
#define GTA_ARENA_HEALTH_MAX   100
#define GTA_ARENA_ARMOUR       10     /* GTA_PICKUP_ARMOUR */

typedef struct {
    int bx, by, kind, amount, respawn_s;
    int slot;           /* index in gta_pickups.p[], -1 = never placed */
    long wait;          /* ticks until it comes back, 0 = there */
} gta_arena_crate;

typedef struct {
    char name[GTA_ARENA_NAME];
    int  city;
    int  x0, y0, x1, y1;
    int  n_starts;
    int  start_x[GTA_ARENA_MAX_STARTS], start_y[GTA_ARENA_MAX_STARTS];
    int  start_face[GTA_ARENA_MAX_STARTS];
    int  n_crates;
    gta_arena_crate crate[GTA_ARENA_MAX_CRATES];
    int  cars, peds;    /* -1 = not given, leave the game's own */
} gta_arena;

/* THE ACTIVE RECTANGLE, as plain globals so the walk test is one compare
 * and costs single player one load of a zero. */
extern int gta_arena_on;
extern int gta_arena_x0, gta_arena_y0, gta_arena_x1, gta_arena_y1;

#define GTA_ARENA_OUT(bx, by) \
    (gta_arena_on && ((bx) < gta_arena_x0 || (bx) > gta_arena_x1 || \
                      (by) < gta_arena_y0 || (by) > gta_arena_y1))

/* Read section [name] of `path`. 0 on success; -1 no file, -2 no such
 * arena, -3 the section has no valid rect. Nothing is activated. */
int  gta_arena_load(const char *path, const char *name, gta_arena *a);

/* Make `a` the arena: the globals above, the navigation grid rewritten.
 * Host tools call this alone. */
void gta_arena_apply_nav(const gta_arena *a, gta_nav *nav);

/* Keep the wall after gta_nav_update() rewrote one cell. */
void gta_arena_nav_fix(gta_nav *nav, int bx, int by, int bz);

/* THE GAME'S ENTRY: `arena <name>` from autodrive.txt (or opts.txt).
 * Loads GTADATA/arenas.ini, checks the city, rewrites the grid, retires the
 * cars and people already outside, sets the traffic / passer-by limits and
 * puts down the crates. Returns 1 with the first start's block and facing
 * in *sx, *sy, *sface (the caller moves the player there), 0 on any
 * failure, which is logged and leaves the game exactly as it was.
 * `traffic` and `peds` are gta_traffic * and gta_peds *; void here so
 * this header stays light for gta_player.c and gta_nav.c. */
int  gta_arena_start(const char *ini_path, const char *name, gta_nav *nav,
                     gta_pickups *pk, void *traffic, void *peds,
                     int *sx, int *sy, int *sface);

/* The parse hook: if `line` is "arena <name>", start it (as above) with
 * GTADATA/arenas.ini under `dir` and return 1. */
int  gta_arena_cmd(const char *line, const char *dir, gta_nav *nav,
                   gta_pickups *pk, void *traffic, void *peds,
                   int *sx, int *sy, int *sface);

/* Once a simulation tick (50 Hz): crate respawns, and a log line once a
 * second while the player (x,y 16.16 world px) is within a block of the
 * edge - the proof that the wall stops him. */
void gta_arena_tick(gta_pickups *pk, long x, long y, int in_car);

/* A health crate taken: +50, capped. Logs it. */
void gta_arena_heal(int *health, int amount);

/* The camera's centre stays inside the rectangle (16.16 world px). */
void gta_arena_clamp_cam(long *cam_x, long *cam_y);

/* After gta_render_frame(): everything outside the rectangle's outline at
 * grid level `layer` (the floor the player walks on) is darkened through a
 * palette remap - a night tint. The inside is untouched. */
void gta_arena_shade(gta_view *v, int layer);

/* The remap itself, built from a palette (768 bytes RGB 0..255). */
void gta_arena_build_shade(const unsigned char *pal, unsigned char lut[256]);

/* The rectangle's outline on screen at grid level g, in pixels, clipped to
 * nothing: x0 <= x < x1, y0 <= y < y1 is inside. For the host check. */
void gta_arena_screen_rect(const gta_view *v, int g,
                           long *x0, long *y0, long *x1, long *y1);

/* The active arena, or NULL. */
const gta_arena *gta_arena_current(void);

#endif /* GTA_ARENA_H */
