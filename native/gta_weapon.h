/* Weapons - Phase 5 item 5: what leaves the gun, and what it does when it
 * arrives.
 *
 * THE RULES ARE THE ORIGINAL'S. Its projectiles are ordinary map objects
 * carrying a heading and a speed and no velocity vector, and there are three
 * of them:
 *
 *   THE BULLET (object 0x4a), fired by the pistol and the machine gun. It is
 *   born 2 units BEHIND the shooter's centre when he stands, 3 back and 4 to
 *   the gun hand when he runs, moves 15 units a tick, and is dead after 20 of
 *   them - four and a half blocks. Every tick it is tested in a box four
 *   units wide and a speed long: the first pedestrian, then the cars, then
 *   the block under it, where a building wall or the water stops it and
 *   leaves a splat (object 0xd). There is no muzzle flash; the tracer is the
 *   bullet's own sprite.
 *
 *   THE ROCKET (object 0x1f) starts 12 units ahead, accelerates from 10 units
 *   a tick to 15, has NO range limit, and explodes on the first thing it
 *   meets. The explosion is four quadrant sprites of twelve frames and it
 *   kills outright inside 35 units, sets alight out to 61, and writes off any
 *   car within 65.
 *
 *   THE FLAME (object 0x4b) is a puff a tick: it starts at the shooter's own
 *   speed plus four, accelerates to seven, lives ten frames - about a block
 *   and a bit - and sets alight every pedestrian it passes through rather
 *   than stopping on the first. A burning man runs, and burns to death in a
 *   hundred ticks.
 *
 * Units: the original's 64 per block are half-pixels here (32 world px a
 * block, 16.16), so "15 units a tick" is 7.5 px and "2 units behind" is one
 * pixel. Ticks are ticks - the projectile update runs once per game tick in
 * the original as well, so no 1.5 scaling applies to a bullet's life.
 *
 * Not built yet: the crates that hold the weapons, the friendly-fire groups,
 * armour, the free-standing fires a rocket leaves against a wall, and the
 * chain explosion of a wrecked car.
 *
 * Portable C89, no floats, no Amiga headers. Licence: MIT (ours).
 */
#ifndef GTA_WEAPON_H
#define GTA_WEAPON_H

#include "gta_nav.h"
#include "gta_tiles.h"
#include "gta_render.h"
#include "gta_peds.h"
#include "gta_traffic.h"
#include "gta_score.h"
#include "gta_pickup.h"

/* The weapons, in the original's own order - the order X and Z cycle. */
#define GTA_WEAPON_FIST    0
#define GTA_WEAPON_PISTOL  1
#define GTA_WEAPON_MG      2
#define GTA_WEAPON_ROCKET  3
#define GTA_WEAPON_FLAME   4
#define GTA_WEAPON_COUNT   5

/* What a crate of each holds, and how many shots one unit of ammunition is
 * good for (the machine gun and the flamethrower spend one unit per five).
 *
 * THREE TIMES THE ORIGINAL'S, on the developer's instruction ("dodaj tez 3x
 * tyle amunicji do kazdej broni"). The original's numbers are 20/20/5/10 and
 * they are sized for a city full of crates to top up from; this port has no
 * crates yet, so what you are given at the start is all there is. */
#define GTA_AMMO_PISTOL   60
#define GTA_AMMO_MG       60
#define GTA_AMMO_ROCKET   15
#define GTA_AMMO_FLAME    30
#define GTA_AMMO_PER_UNIT  5

/* Ticks between shots: the pistol 10 (15 for an AI shooter), the machine gun
 * and the flamethrower every other tick, the rocket 20. */
#define GTA_COOL_PISTOL   10
#define GTA_COOL_MG        1
#define GTA_COOL_ROCKET   20
#define GTA_COOL_FLAME     1

/* The original's pool is forty, for every kind of projectile at once. */
#define GTA_MAX_BULLETS   40
#define GTA_MAX_EXPLOSIONS 4

/* Projectile kinds. */
#define GTA_PROJ_BULLET   0
#define GTA_PROJ_ROCKET   1
#define GTA_PROJ_FLAME    2

/* A speed of one unit is half a world pixel, and the step is taken as
 * `gta_sin(a) * GTA_SPEED_Q14(units)` in 16.16 - see gta_weapon.c. */
#define GTA_SPEED_Q14(units)  ((units) * 2)
#define GTA_BULLET_SPEED  15
#define GTA_BULLET_LIFE   20
#define GTA_ROCKET_SPEED  10
#define GTA_ROCKET_SPEED_MAX 15
#define GTA_FLAME_FRAMES  10

/* The explosion: twelve frames a quadrant, two ORIGINAL ticks a frame, and
 * the original's routine runs at 25 Hz beside the object tick: four of the port's. */
#define GTA_EXPL_FRAMES   12
#define GTA_EXPL_TICKS     4
/* Its reach, in world pixels (the original's 35 / 61 / 65 units). */
#define GTA_EXPL_KILL_PX  17
#define GTA_EXPL_BURN_PX  30
#define GTA_EXPL_CAR_PX   32

/* Where a bullet stopped: the splat object 0xd. The original leaves it as a
 * map object; the developer does not want a trail of them on the map
 * ("slad strzalow zostaje na mapie", 2026-09-02), so here it is a brief
 * flash where the round struck. */
#define GTA_MAX_SPLATS    16
#define GTA_SPLAT_TICKS   5     /* game frames: 5 in GTA8.EXE (~214 ms) */

/* The object types whose sprites the weapons draw - indices into the .til's
 * object table (gta_tiles.objects), which is the game's own object_info:
 * `gtadump objinfo` prints it. */
#define GTA_OBJ_SPLAT     0x0d
#define GTA_OBJ_ROCKET    0x1f
#define GTA_OBJ_FIRE      0x2e
#define GTA_OBJ_BULLET    0x4a
#define GTA_OBJ_FLAME     0x4b

typedef struct {
    long x, y;              /* 16.16 world px */
    int  layer;
    int  heading;           /* 0..255, the direction of travel */
    int  kind;              /* GTA_PROJ_* */
    int  speed;             /* units a tick */
    int  frame;             /* 1..n, the sprite within the object's run */
    int  life;              /* ticks left; 0 = no limit (the rocket) */
    int  owner;             /* ped index of the shooter, -1 = the player */
    int  weapon;            /* GTA_WEAPON_* it came out of (multiplayer damage) */
    int  grace;             /* ticks before it can hit anything - so a running
                             * shooter does not run into his own shot */
    int  alive;
} gta_bullet;

typedef struct {
    long x, y;
    int  layer;
    int  ticks;             /* 0 = free */
} gta_splat;

typedef struct {
    long x, y;
    int  layer;
    int  frame;             /* 1..GTA_EXPL_FRAMES, 0 = free */
    int  tick;
} gta_explosion;

/* A FREE-STANDING FIRE - what a rocket leaves on the wall it burst against
 * (the original's 0x12 fires, 0x13 when they burn down). Every tick it sets
 * alight any ped within GTA_FIRE_REACH_PX and puts damage on a car standing
 * in it; it burns for GTA_FIRE_TICKS. Drawn with the burning man's fire. */
#define GTA_MAX_FIRES     8
#define GTA_FIRE_TICKS    250
#define GTA_BLAST_FUSE    21     /* 10 game frames in 50 Hz ticks */
#define GTA_WRECK_PAY_PX  256  /* 8 blocks: GTA8.EXE pays at 7, not at 8 */
#define GTA_WALL_FIRE_TICKS 1100   /* a rocket's wall fire: ~22 s (GTA8.EXE) */
#define GTA_FIRE_REACH_PX 8
#define GTA_FIRE_CAR_EVERY 4       /* +5 damage this often */
typedef struct {
    long x, y;
    int  layer;
    int  ticks;             /* 0 = out */
    int  frame, frame_tick;
} gta_fire;

typedef struct {
    gta_bullet b[GTA_MAX_BULLETS];
    gta_fire   f[GTA_MAX_FIRES];
    gta_splat  s[GTA_MAX_SPLATS];
    gta_explosion x[GTA_MAX_EXPLOSIONS];
    int splat_next;
    /* Resolved once from the tile set, so nothing downstream has to know
     * which object type draws what. -1 when the style has no such object. */
    int spr_bullet, spr_rocket, spr_flame, spr_splat, spr_expl;
    long stat_fired, stat_ped, stat_car, stat_wall, stat_expired, stat_expl;
    /* The crates, when the game has any: a shot opens the one it meets. */
    gta_pickups *pk;
    long stat_crate;
    int  spr_fire;          /* the ped fire object, seven frames */
    long stat_fires;

    /* THE PLAYER AS A TARGET. He is neither a ped in the pool nor a car in
     * the fleet, so an AI shooter's bullet, an explosion and a fire have to
     * be told where he is; what they did to him is counted here and read
     * once a tick by the game (gta_weapons_player_damage). */
    /* ...and since multiplayer (MULTIPLAYER_PLAN.md M3) there are up to
     * GTA_WEAPONS_TARGETS of him: target 0 is player 1, the one single
     * player has. A player's shot carries owner -1 - k (k his target
     * index) and hits every player but k; an AI shot hits them all. */
#define GTA_WEAPONS_TARGETS 4
    int  pl_active[GTA_WEAPONS_TARGETS], pl_in_car[GTA_WEAPONS_TARGETS];
    int  pl_layer[GTA_WEAPONS_TARGETS], pl_hl[GTA_WEAPONS_TARGETS];
    int  pl_hw[GTA_WEAPONS_TARGETS];
    long pl_x[GTA_WEAPONS_TARGETS], pl_y[GTA_WEAPONS_TARGETS];
    int  pl_hit_bullets[GTA_WEAPONS_TARGETS], pl_hit_car[GTA_WEAPONS_TARGETS];
    int  pl_blast[GTA_WEAPONS_TARGETS], pl_burn[GTA_WEAPONS_TARGETS];
    int  pl_last_by[GTA_WEAPONS_TARGETS];  /* who hurt him last: -1 nobody/AI, else target index */
    int  blast_by;          /* the player whose shot made the blast going off, -1 none */
    /* MULTIPLAYER: what a player's shot did to another, in health points by
     * the match's table (gta_weapons_mp_damage), and whose score a player's
     * shot pays into - player 0's (the `sc` argument) when 0. */
    int  pl_hit_dmg[GTA_WEAPONS_TARGETS];
    gta_score *scores[GTA_WEAPONS_TARGETS];

    /* THE ORIGINAL'S GAME FRAME. Every constant above that counts frames -
     * the cooldowns, the bullet's speed and 20-frame life, the rocket's
     * speed-up, the flame's frames, the splat - is per 23.333 Hz game frame
     * (three VGA frames), and the port ticks at 50 Hz. Counted per tick they
     * ran 2.14 times fast: the machine gun at 50 rounds a second, measured
     * in GTA8.EXE at one a game frame. `gf` is 1 on the ticks where a game
     * frame falls: 7 of every 15, the same ratio gta_vehphys steps on. */
    int  gf_acc, gf;
} gta_weapons;

/* Advance the game-frame clock; call once per 50 Hz tick, before anything
 * fires or the projectiles move. Returns 1 on a game frame. */
int gta_weapons_frame(gta_weapons *w);

void gta_weapons_init(gta_weapons *w, const gta_tiles *t);
void gta_weapons_set_pickups(gta_weapons *w, gta_pickups *pk);

/* Where the player is this tick: on foot (a six-pixel body) or in a car of
 * half-extents hl x hw. */
void gta_weapons_set_player(gta_weapons *w, long x, long y, int layer,
                            int in_car, int hl, int hw);

/* What hit him since the last call: AI bullets on foot, AI bullets on his
 * car, explosions in the kill radius, ticks of fire. Cleared by the call. */
void gta_weapons_player_damage(gta_weapons *w, int *bullets, int *car_hits,
                               int *blast, int *burn);

/* The same two for any player k (0 is the one above); active 0 takes him
 * out of the targets. *by is who hurt him last (target index, -1 none). */
void gta_weapons_set_target(gta_weapons *w, int k, int active, long x, long y,
                            int layer, int in_car, int hl, int hw);
void gta_weapons_target_damage(gta_weapons *w, int k, int *bullets,
                               int *car_hits, int *blast, int *burn, int *by);

/* One shot of `weapon` from a shooter at (x,y) facing `angle`; `running`
 * picks the original's running muzzle offset and grace, and is also the
 * shooter's speed for the flame. `owner` is the shooter's ped index, -1 for
 * the player. Returns 0 when nothing was fired (the pool is full, or the
 * weapon does not throw anything). */
int gta_weapons_fire(gta_weapons *w, int weapon, long x, long y, int layer,
                     int angle, int running, int owner);

/* How long the shooter must wait before `weapon` fires again. */
int gta_weapons_cooldown(int weapon);

/* One tick: every projectile moves and is tested, in the original's order,
 * against the pedestrians, the fleet's cars and the block under it; the
 * explosions and the splats age. A hit scores through `sc` - the original
 * awards the kill where the shot lands, not where the body comes to rest. */
void gta_weapons_tick(gta_weapons *w, const gta_nav *nav, gta_peds *peds,
                      gta_traffic *tr, const gta_tiles *t, gta_score *sc);

/* Two passes, because a splat belongs under the traffic and a rocket over
 * it: the ground marks first, then everything in the air. */
void gta_weapons_draw_ground(const gta_weapons *w, gta_view *v);
void gta_weapons_draw_air(const gta_weapons *w, gta_view *v);

int gta_weapons_alive(const gta_weapons *w);

/* A blast at (x,y) - the rocket's, and a wrecked car's. Kills pedestrians
 * inside GTA_EXPL_KILL_PX, sets them alight out to GTA_EXPL_BURN_PX, and
 * writes off cars within GTA_EXPL_CAR_PX (which arms their own fuses). */
void gta_weapons_explode(gta_weapons *w, long x, long y, int layer,
                         gta_peds *peds, gta_traffic *tr, gta_score *sc,
                         int by_player);

/* THE SCRIPT'S EXPLOSION - EXPLODE and PLAIN_EXPL_BUILDING (MISSIONS.md,
 * the original's 0x43e30 and 0x440e0). It goes off on one FACE of a block:
 * face 0 is the west side, 1 the east, 2 the north, 3 the south; the blast
 * is the ordinary one and two fires are left against the wall either side of
 * it. The original's EXPLODE also scatters four debris objects (map objects
 * 0x2b..0x2e and two 5s); this port has no debris objects yet, so both
 * commands look the same here. (wx,wy) come back as where it went off. */
void gta_weapons_explode_face(gta_weapons *w, int bx, int by, int layer,
                              int face, gta_peds *peds, gta_traffic *tr,
                              gta_score *sc, int by_player,
                              long *wx, long *wy);

/* The five bursts of a car coming apart: its centre and its four corners,
 * as the original does it. */
/* What one bullet costs a vehicle of this class - see the definition. */
int gta_weapons_bullet_damage(const gta_car_info *ci, int damage);

void gta_weapons_wreck_car(gta_weapons *w, const gta_car_info *ci,
                           long cx, long cy, int face, int layer,
                           gta_peds *peds, gta_traffic *tr, gta_score *sc,
                           int by_player);

/* Health points one hit of `weapon` takes off a player in a match
 * (MULTIPLAYER_PLAN.md 3: pistol 20, machine gun 8; rockets and flames go
 * through the blast and the fire, as for everyone). */
int gta_weapons_mp_damage(int weapon);

/* ...and the total of those since the last call, for player k. */
int gta_weapons_target_hp(gta_weapons *w, int k);

#endif /* GTA_WEAPON_H */
