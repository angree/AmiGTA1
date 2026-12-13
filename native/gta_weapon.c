/* Weapons - the projectiles, their flight and their hits. gta_weapon.h says
 * whose rules these are. Portable C89, no floats, no Amiga headers. */
#include <stdio.h>
#include <string.h>

#include "gta_weapon.h"
#include "gta_trig.h"
#include "gta_car.h"
#include "gta_style.h"      /* GTA_SPR_EX - the explosion sprite category */
#include "gta_player.h"     /* GTA_SPRITE_ART_SOUTH, the ground types */

void gta_weapons_init(gta_weapons *w, const gta_tiles *t)
{
    memset(w, 0, sizeof *w);
    w->blast_by = -1;
    {
        int k_;
        for (k_ = 0; k_ < GTA_WEAPONS_TARGETS; k_++)
            w->pl_last_by[k_] = -1;
    }
    /* EVERY SPRITE COMES OUT OF THE GAME'S OWN OBJECT TABLE, resolved once.
     * An object's run of frames starts AT its base sprite: the bullet stays
     * on frame 1 and draws the base, the rocket cycles three, the flame ten.
     * The explosion is not an object at all - it is a sprite category of its
     * own, 48 frames = four quadrants of twelve. */
    w->spr_bullet = gta_tiles_object_sprite(t, GTA_OBJ_BULLET);
    w->spr_rocket = gta_tiles_object_sprite(t, GTA_OBJ_ROCKET);
    w->spr_flame  = gta_tiles_object_sprite(t, GTA_OBJ_FLAME);
    w->spr_splat  = gta_tiles_object_sprite(t, GTA_OBJ_SPLAT);
    w->spr_expl   = gta_tiles_sprite_count(t, GTA_SPR_EX) >= 4 * GTA_EXPL_FRAMES
                  ? gta_tiles_sprite_base(t, GTA_SPR_EX) : -1;
    w->spr_fire = gta_tiles_object_sprite(t, 0x2e);
}

int gta_weapons_alive(const gta_weapons *w)
{
    int i, n = 0;
    for (i = 0; i < GTA_MAX_BULLETS; i++)
        n += w->b[i].alive;
    return n;
}

int gta_weapons_frame(gta_weapons *w)
{
    w->gf_acc += 7;
    w->gf = 0;
    if (w->gf_acc >= 15) {
        w->gf_acc -= 15;
        w->gf = 1;
    }
    return w->gf;
}

int gta_weapons_cooldown(int weapon)
{
    switch (weapon) {
    case GTA_WEAPON_PISTOL: return GTA_COOL_PISTOL;
    case GTA_WEAPON_MG:     return GTA_COOL_MG;
    case GTA_WEAPON_ROCKET: return GTA_COOL_ROCKET;
    case GTA_WEAPON_FLAME:  return GTA_COOL_FLAME;
    default:                return 0;
    }
}

static void splat(gta_weapons *w, long x, long y, int layer)
{
    gta_splat *s = &w->s[w->splat_next];
    w->splat_next = (w->splat_next + 1) % GTA_MAX_SPLATS;
    s->x = x; s->y = y; s->layer = layer;
    s->ticks = GTA_SPLAT_TICKS;
}

/* THE EXPLOSION. Four quadrant sprites a block across, twelve frames each at
 * two ticks a frame; the damage is dealt once, here, and the sprites are only
 * what it looks like afterwards. */
/* A fire on the ground at (x,y): the next free slot, or the oldest. */
static void fire_light(gta_weapons *w, long x, long y, int layer, int ticks)
{
    int i, pick = 0;
    for (i = 0; i < GTA_MAX_FIRES; i++) {
        if (w->f[i].ticks == 0) { pick = i; break; }
        if (w->f[i].ticks < w->f[pick].ticks) pick = i;
    }
    w->f[pick].x = x;
    w->f[pick].y = y;
    w->f[pick].layer = layer;
    w->f[pick].ticks = ticks;
    w->f[pick].frame = 0;
    w->f[pick].frame_tick = 0;
    w->stat_fires++;
}

void gta_weapons_set_target(gta_weapons *w, int k, int active, long x, long y,
                            int layer, int in_car, int hl, int hw)
{
    if (k < 0 || k >= GTA_WEAPONS_TARGETS) return;
    w->pl_active[k] = active;
    w->pl_x[k] = x; w->pl_y[k] = y; w->pl_layer[k] = layer;
    w->pl_in_car[k] = in_car; w->pl_hl[k] = hl; w->pl_hw[k] = hw;
}

void gta_weapons_set_player(gta_weapons *w, long x, long y, int layer,
                            int in_car, int hl, int hw)
{
    gta_weapons_set_target(w, 0, 1, x, y, layer, in_car, hl, hw);
}

void gta_weapons_target_damage(gta_weapons *w, int k, int *bullets,
                               int *car_hits, int *blast, int *burn, int *by)
{
    *bullets = w->pl_hit_bullets[k]; *car_hits = w->pl_hit_car[k];
    *blast = w->pl_blast[k]; *burn = w->pl_burn[k];
    if (by) *by = w->pl_last_by[k];
    w->pl_hit_bullets[k] = w->pl_hit_car[k] = w->pl_blast[k] = 0;
    w->pl_burn[k] = 0;
}

void gta_weapons_player_damage(gta_weapons *w, int *bullets, int *car_hits,
                               int *blast, int *burn)
{
    gta_weapons_target_damage(w, 0, bullets, car_hits, blast, burn, 0);
}

/* Is player k's body within `r` px of (x,y) on `layer`? On foot his body
 * is six pixels; in a car the car's box, squared off. */
static int player_within(const gta_weapons *w, int k, long x, long y,
                         int layer, int r)
{
    long dx, dy;
    int reach;
    if (!w->pl_active[k] || w->pl_layer[k] != layer) return 0;
    reach = w->pl_in_car[k] ? (w->pl_hl[k] > w->pl_hw[k] ? w->pl_hl[k]
                                                          : w->pl_hw[k]) : 6;
    reach += r;
    dx = (w->pl_x[k] - x) >> 16; if (dx < 0) dx = -dx;
    dy = (w->pl_y[k] - y) >> 16; if (dy < 0) dy = -dy;
    return dx <= reach && dy <= reach;
}

/* Did this tick's step of a shot, (x0,y0) -> (x1,y1), pass through the
 * player ON FOOT? Points every 4 px or closer along the step, each tested
 * with his 6 px body plus the bullet's own 1 (the original's +/-2 units,
 * WEAPONS.md, halved). The older test used one box widened by half the
 * step; at a pistol's speed that was ~16 px, so a gunman's deliberate 8 px
 * miss (the research notes section 3) always hit. */
static int player_on_path(const gta_weapons *w, int pk, long x0, long y0,
                          long x1, long y1, int layer)
{
    long ddx = x1 - x0, ddy = y1 - y0;
    long ax = ddx < 0 ? -ddx : ddx, ay = ddy < 0 ? -ddy : ddy;
    int n = (int)(((ax > ay ? ax : ay) >> 18) + 1), k;
    for (k = 1; k <= n; k++)
        if (player_within(w, pk, x0 + ddx / n * k, y0 + ddy / n * k, layer, 1))
            return 1;
    return 0;
}

/* Which player does this step of a shot hit, or -1? An AI shot (owner >= 0)
 * can hit any player; a player's (owner -1 - k) any player but k. */
static int shot_on_player(const gta_weapons *w, const gta_bullet *b,
                          long ox, long oy)
{
    int k, from = b->owner < 0 ? -1 - b->owner : -1;
    for (k = 0; k < GTA_WEAPONS_TARGETS; k++) {
        if (k == from || !w->pl_active[k])
            continue;
        if (w->pl_in_car[k]
            ? player_within(w, k, b->x, b->y, b->layer, b->speed / 2 + 2)
            : player_on_path(w, k, ox, oy, b->x, b->y, b->layer))
            return k;
    }
    return -1;
}

int gta_weapons_mp_damage(int weapon)
{
    switch (weapon) {
    case GTA_WEAPON_PISTOL: return 20;
    case GTA_WEAPON_MG:     return 8;
    default:                return 10;
    }
}

int gta_weapons_target_hp(gta_weapons *w, int k)
{
    int d = w->pl_hit_dmg[k];
    w->pl_hit_dmg[k] = 0;
    return d;
}

void gta_weapons_set_pickups(gta_weapons *w, gta_pickups *pk)
{
    w->pk = pk;
}

void gta_weapons_explode_face(gta_weapons *w, int bx, int by, int layer,
                              int face, gta_peds *peds, gta_traffic *tr,
                              gta_score *sc, int by_player,
                              long *wx, long *wy)
{
    /* just OUTSIDE the block's side, so the blast and the fires stand in
     * the street and not inside the wall they are burning */
    long cx = ((long)bx * 32 + 16) << 16, cy = ((long)by * 32 + 16) << 16;
    long ox = 0, oy = 0, sx = 0, sy = 0;
    switch (face & 3) {
    case 0:  ox = -(20L << 16); sy = 10L << 16; break;     /* west  */
    case 1:  ox =  (20L << 16); sy = 10L << 16; break;     /* east  */
    case 2:  oy = -(20L << 16); sx = 10L << 16; break;     /* north */
    default: oy =  (20L << 16); sx = 10L << 16; break;     /* south */
    }
    gta_weapons_explode(w, cx + ox, cy + oy, layer, peds, tr, sc, by_player);
    fire_light(w, cx + ox + sx, cy + oy + sy, layer, GTA_FIRE_TICKS);
    fire_light(w, cx + ox - sx, cy + oy - sy, layer, GTA_FIRE_TICKS);
    if (wx) *wx = cx + ox;
    if (wy) *wy = cy + oy;
}

void gta_weapons_explode(gta_weapons *w, long x, long y, int layer,
                         gta_peds *peds, gta_traffic *tr, gta_score *sc,
                         int by_player)
{
    int i;

    for (i = 0; i < GTA_MAX_EXPLOSIONS; i++)
        if (w->x[i].frame == 0) {
            w->x[i].x = x; w->x[i].y = y; w->x[i].layer = layer;
            w->x[i].frame = 1; w->x[i].tick = 0;
            break;
        }
    w->stat_expl++;

    /* THE PEOPLE: killed outright close in, set alight further out. */
    for (i = 0; i < GTA_MAX_PEDS; i++) {
        gta_ped *p = &peds->p[i];
        long dx, dy;
        if (!p->alive || p->corpse || p->layer != layer)
            continue;
        dx = (p->x - x) >> 16;
        dy = (p->y - y) >> 16;
        if (dx < 0) dx = -dx;
        if (dy < 0) dy = -dy;
        if (dx > GTA_EXPL_BURN_PX || dy > GTA_EXPL_BURN_PX)
            continue;
        if (dx <= GTA_EXPL_KILL_PX && dy <= GTA_EXPL_KILL_PX) {
            gta_peds_kill(peds, i);
            if (sc && by_player) {
                gta_score_event(sc, gta_peds_score_type(peds, i),
                                GTA_SCORE_REASON_BLOWN);
                gta_score_crime(sc, GTA_CRIME_MURDER);
            }
        } else {
            int was_alight = peds->p[i].burn > 0;
            gta_peds_burn(peds, i, x, y);
            /* SET ALIGHT, NOT KILLED: GTA8.EXE pays him as burnt when he
             * dies (Payphone City's measurement), not now */
            if (sc && by_player && !was_alight)
                peds->p[i].owed = 1;
        }
    }

    /* THE CRATES within the square. */
    if (w->pk)
        gta_pickups_open_at(w->pk, x, y, layer, GTA_EXPL_KILL_PX);
    /* THE PLAYERS: killed in the inner ring, set alight in the outer. */
    for (i = 0; i < GTA_WEAPONS_TARGETS; i++) {
        if (player_within(w, i, x, y, layer, GTA_EXPL_KILL_PX))
            w->pl_blast[i]++;
        else if (player_within(w, i, x, y, layer, GTA_EXPL_BURN_PX))
            w->pl_burn[i] += 20;
        else
            continue;
        w->pl_last_by[i] = w->blast_by;
    }

    /* THE CARS: anything this close is written off. */
    for (i = 0; i < tr->n; i++) {
        gta_car *c = &tr->cars[i];
        long dx, dy;
        if (c->done || c->layer != layer)
            continue;
        dx = (c->x - x) >> 16;
        dy = (c->y - y) >> 16;
        if (dx < 0) dx = -dx;
        if (dy < 0) dy = -dy;
        if (dx <= GTA_EXPL_CAR_PX && dy <= GTA_EXPL_CAR_PX
            && c->damage < GTA_CAR_WRECKED) {
            /* A blast writes a car off outright; its own fuse then runs and
             * it goes up a moment later, which is the chain reaction. */
            c->damage = GTA_CAR_WRECKED;
            c->dmg_bits |= GTA_DELTA_DMG_MASK;
            c->culprit = (unsigned char)(by_player != 0);
            /* ...and it goes up TEN GAME FRAMES later, not after the long
             * burn a car you shot gets (GTA_CAR_FUSE, the developer's
             * warning time). The original's blast sets car+0x10d = 10
             * (CARDAMAGE.md); GTA8.EXE was measured going off 10 frames
             * after the car whose blast caught it. Inside the 13-frame
             * streak window, so a chain doubles as it does there. */
            if (c->fuse == 0)
                c->fuse = GTA_BLAST_FUSE;
        }
    }
}

/* WHAT ONE BULLET COSTS A VEHICLE, as the original charges it.
 *
 * Five points, or TWO when the vehicle's class is a bus or one of the
 * juggernaut halves - the heavy bodies. Sixteen pistol shots wreck a saloon
 * or a police car, thirty-nine wreck a tanker, a bus or a firetruck; the
 * port charged five to everything, so the police took a tanker apart in
 * twenty ("teraz tez jezdzilem cysterna i dosyc szybko mi ja zniszczyla
 * policja"). Above seventy-five the next hit finishes it outright, which is
 * the original's own rule and not a rounding of ours. */
int gta_weapons_bullet_damage(const gta_car_info *ci, int damage)
{
    int step = (ci && ci->vtype <= GTA_VEH_JUGG_BACK) ? 2 : 5;
    if (damage >= 75)
        return GTA_CAR_WRECKED - damage;    /* the finisher */
    return step;
}

void gta_weapons_wreck_car(gta_weapons *w, const gta_car_info *ci,
                           long cx, long cy, int face, int layer,
                           gta_peds *peds, gta_traffic *tr, gta_score *sc,
                           int by_player)
{
    long fx = gta_sin(face), fy = -gta_cos(face);
    long rx = gta_cos(face), ry = gta_sin(face);
    long hl = gta_car_world_len(ci) / 2, hw = gta_car_world_wid(ci) / 2;
    int q;

    /* HOW MANY BLASTS, and it is the vehicle's class that says
     * as the original does it: a bike or a car goes up in
     * ONE, anything heavier in THREE - the centre and both ends of the body
     * - and the TANKER in FIVE, the three plus a pair a quarter of its
     * length either side. The five corners this used to draw are the
     * original's BOMB, not an ordinary wreck, so every burning saloon threw
     * a spread that only a tanker should.
     *
     * The tanker is the one vehicle with a bus class and a body over a
     * hundred and ten world pixels long; testing the shape rather than a
     * model number keeps the rule with the data, where the three cities
     * disagree about model ids. */
    int n = 1;
    if (ci->vtype <= GTA_VEH_JUGG_BACK || ci->vtype == GTA_VEH_TRAIN ||
        ci->vtype == GTA_VEH_TRAM || ci->vtype == GTA_VEH_BOAT ||
        ci->vtype == GTA_VEH_TANK)
        n = (ci->vtype <= GTA_VEH_JUGG_BACK && hl * 2 >= 110) ? 5 : 3;

    gta_weapons_explode(w, cx, cy, layer, peds, tr, sc, by_player);
    for (q = 1; q < n; q++) {
        /* 1,2 are the two ends; 3,4 the tanker's extra pair at a quarter. */
        long a = (q & 1) ? hl : -hl;
        if (q >= 3) a /= 2;
        {
            long ex = cx + fx * (a * 4);
            long ey = cy + fy * (a * 4);
            gta_weapons_explode(w, ex, ey, layer, peds, tr, sc, by_player);
        }
    }
    (void)rx; (void)ry; (void)hw;
}

/* THE FUSES, once a tick. A car that has taken a hundred points burns for
 * GTA_CAR_FUSE ticks - long enough to get away from it, or not - and then
 * comes apart. Its driver is dragged out of nothing: the fleet's cars carry
 * no passengers yet, so there is nobody in it to kill. */
static void wreck_sweep(gta_weapons *w, gta_peds *peds, gta_traffic *tr,
                        const gta_tiles *t, gta_score *sc)
{
    int i;
    for (i = 0; i < tr->n; i++) {
        gta_car *c = &tr->cars[i];
        /* ALREADY BURNT IS NOT BURNING. A wreck keeps its hundred points of
         * damage for ever - that is what makes it a wreck - so without this
         * the sweep finds it again on the very next tick, lights the fuse
         * again, and the same car explodes over and over: the log filled with
         * "car 7 blew up" / "car 7 is a write-off" in an endless loop. */
        if (c->done || c->wrecked || c->damage < GTA_CAR_WRECKED)
            continue;
        if (c->fuse == 0) {
            c->fuse = GTA_CAR_FUSE;
            c->dmg_bits |= GTA_DELTA_DMG_MASK;
            printf("gta: car %d (model %d) is a write-off - burning\n",
                   i, c->model);
            continue;
        }
        if (--c->fuse > 0)
            continue;
        printf("gta: car %d (model %d) blew up at (%ld,%ld)\n", i, c->model,
               c->x >> 16, c->y >> 16);
        gta_weapons_wreck_car(w, &t->cars[c->model], c->x, c->y, c->face,
                              c->layer, peds, tr, sc, c->culprit);
        /* THE WRECK PAYS ONLY IF HE DID IT, AND ONLY NEAR HIM.
         * the original's routine l.98-125: no culprit, no score; a police car (models
         * 4 and 0x20) scores type 0x28, the ambulance 0x29, the fire engine
         * 0x2a (300 each), anything else 0x14 (100), through the streak, so
         * a chain doubles: 100, 200, 400. And GTA8.EXE pays nothing for a
         * wreck eight or more blocks from him (measured in DOSBox-X by
         * Payphone City's author: 7 pays, 8 does not, across and up the
         * screen alike). The port paid 100 for every car that blew up. */
        if (sc && c->culprit && w->pl_active[0]) {
            long ddx = (c->x - w->pl_x[0]) >> 16, ddy = (c->y - w->pl_y[0]) >> 16;
            if (ddx < 0) ddx = -ddx;
            if (ddy < 0) ddy = -ddy;
            if (ddx < GTA_WRECK_PAY_PX && ddy < GTA_WRECK_PAY_PX) {
                int ty = (c->model == 4 || c->model == 0x20) ? 0x28
                       : c->model == 5 ? 0x29 : c->model == 0x2a ? 0x2a
                       : 0x14;
                long a = gta_score_event(sc, ty, 0);
                printf("gta: wreck pays %ld (type 0x%x)\n", a, ty);
            }
        }
        /* AND THE WRECK STAYS. It used to be `c->done = 1` - deleted where it
         * stood - so blowing a car up REMOVED it from the street instead of
         * blocking the street with it. Now it sits there, burnt, solid and
         * driverless, until it is well off screen; see GTA_WRECK_KEEP_BLOCKS.
         *
         * `abandoned` is what makes the traffic tick leave it alone: every
         * rule that already skips a car nobody is driving skips this one, so
         * there is no second kind of parked car to keep working. */
        c->wrecked   = 1;
        c->abandoned = 1;
        c->speed     = 0;
        c->knock     = 0;
        c->fuse      = 0;
        c->hold      = 0;
    }
}

int gta_weapons_fire(gta_weapons *w, int weapon, long x, long y, int layer,
                     int angle, int running, int owner)
{
    int i;
    gta_bullet *b;
    /* Q14 forward and right-hand vectors. Q14 x 4 is one pixel in 16.16, so
     * one of the original's units - half a pixel - is Q14 x 2. */
    long fx = gta_sin(angle), fy = -gta_cos(angle);
    long rx = gta_cos(angle), ry = gta_sin(angle);

    if (weapon <= GTA_WEAPON_FIST || weapon >= GTA_WEAPON_COUNT)
        return 0;
    for (i = 0; i < GTA_MAX_BULLETS; i++)
        if (!w->b[i].alive)
            break;
    if (i == GTA_MAX_BULLETS)
        return 0;
    b = &w->b[i];
    b->layer = layer;
    b->heading = angle & 255;
    b->owner = owner;
    b->weapon = weapon;
    b->frame = 1;
    b->grace = 0;
    b->alive = 1;

    switch (weapon) {
    case GTA_WEAPON_PISTOL:
    case GTA_WEAPON_MG:
        b->kind = GTA_PROJ_BULLET;
        b->speed = GTA_BULLET_SPEED;
        b->life = GTA_BULLET_LIFE;
        if (!running) {
            b->x = x - fx * 4;          /* 2 units behind the centre */
            b->y = y - fy * 4;
        } else {
            b->x = x - fx * 6 + rx * 8; /* 3 back, 4 to the gun hand */
            b->y = y - fy * 6 + ry * 8;
            b->grace = 2;
        }
        break;
    case GTA_WEAPON_ROCKET:
        b->kind = GTA_PROJ_ROCKET;
        b->speed = GTA_ROCKET_SPEED;
        b->life = 0;                    /* no range limit at all */
        if (!running) {
            b->x = x + fx * 24 + rx * 4;    /* 12 ahead, 2 aside */
            b->y = y + fy * 24 + ry * 4;
        } else {
            b->x = x + fx * 4 + rx * 12;    /* 2 ahead, 6 aside */
            b->y = y + fy * 4 + ry * 12;
            b->grace = 1;
        }
        break;
    default:                            /* GTA_WEAPON_FLAME */
        b->kind = GTA_PROJ_FLAME;
        /* The shooter's own speed plus four: four units running, one
         * standing - the original reads the ped's speed field. */
        b->speed = (running ? 4 : 1) + 4;
        b->life = 0;                    /* the frame count kills it */
        if (!running) {
            b->x = x + fx * 24;             /* 12 ahead */
            b->y = y + fy * 24;
        } else {
            b->x = x + fx * 36 + rx * 12;   /* 18 ahead, 6 aside */
            b->y = y + fy * 36 + ry * 12;
        }
        break;
    }
    w->stat_fired++;
    return 1;
}

/* The fleet car whose body (x,y) is inside, on `layer`; -1 for none. The
 * same point-in-box as gta_main.c's car_body_hit, with a pixel of margin. */
static int car_at(const gta_traffic *tr, const gta_tiles *t, long x, long y,
                  int layer)
{
    int i;
    for (i = 0; i < tr->n; i++) {
        const gta_car *c = &tr->cars[i];
        const gta_car_info *ci;
        long fx, fy, rx, ry, dx, dy, along, across;
        if (c->done || c->layer != layer)
            continue;
        dx = (x - c->x) >> 16;
        dy = (y - c->y) >> 16;
        if (dx > 80 || dx < -80 || dy > 80 || dy < -80)
            continue;
        ci = &t->cars[c->model];
        fx = gta_sin(c->face); fy = -gta_cos(c->face);
        rx = gta_cos(c->face); ry = gta_sin(c->face);
        along  = (dx * fx + dy * fy) >> 14;
        across = (dx * rx + dy * ry) >> 14;
        if (along < 0)  along  = -along;
        if (across < 0) across = -across;
        if (along <= gta_car_world_len(ci) / 2 + 1
            && across <= gta_car_world_wid(ci) / 2 + 1)
            return i;
    }
    return -1;
}

void gta_weapons_tick(gta_weapons *w, const gta_nav *nav, gta_peds *peds,
                      gta_traffic *tr, const gta_tiles *t, gta_score *sc0)
{
    int i;
    gta_score *sc = sc0;

    w->blast_by = -1;
    /* Splats and projectiles live in game frames (gta_weapons_frame);
     * the fires, explosions and wrecks below were converted to 50 Hz ticks
     * already and keep running on every tick. */
    if (w->gf)
        for (i = 0; i < GTA_MAX_SPLATS; i++)
            if (w->s[i].ticks > 0)
                w->s[i].ticks--;

    /* THE FIRES: they burn down, they animate, and they hurt. A ped within
     * reach catches; a car standing in one takes five points every few
     * ticks (the original's five a tick wrecks a parked car in twenty). */
    for (i = 0; i < GTA_MAX_FIRES; i++) {
        gta_fire *f = &w->f[i];
        int k;
        if (f->ticks == 0) continue;
        f->ticks--;
        /* object 0x2e: 8 frames of 3 original ticks, which are 6 of the port's */
        if (++f->frame_tick >= 6) {
            f->frame_tick = 0;
            f->frame = (f->frame + 1) % 8;
        }
        for (k = 0; k < GTA_MAX_PEDS; k++) {
            gta_ped *p = &peds->p[k];
            long dx, dy;
            if (!p->alive || p->corpse || p->burn > 0 || p->layer != f->layer)
                continue;
            dx = (p->x - f->x) >> 16; if (dx < 0) dx = -dx;
            dy = (p->y - f->y) >> 16; if (dy < 0) dy = -dy;
            if (dx <= GTA_FIRE_REACH_PX && dy <= GTA_FIRE_REACH_PX)
                gta_peds_burn(peds, k, f->x, f->y);
        }
        for (k = 0; k < GTA_WEAPONS_TARGETS; k++)
            if (player_within(w, k, f->x, f->y, f->layer, GTA_FIRE_REACH_PX))
                w->pl_burn[k]++;
        if ((f->ticks % GTA_FIRE_CAR_EVERY) == 0) {
            int ci = car_at(tr, t, f->x, f->y, f->layer);
            if (ci >= 0 && !tr->cars[ci].wrecked && !tr->cars[ci].invuln)
                tr->cars[ci].damage += 5;
        }
    }

    for (i = 0; i < GTA_MAX_EXPLOSIONS; i++)
        if (w->x[i].frame > 0 && ++w->x[i].tick >= GTA_EXPL_TICKS) {
            w->x[i].tick = 0;
            if (++w->x[i].frame > GTA_EXPL_FRAMES)
                w->x[i].frame = 0;
        }

    wreck_sweep(w, peds, tr, t, sc);

    if (!w->gf)
        return;                         /* projectiles step per game frame */
    for (i = 0; i < GTA_MAX_BULLETS; i++) {
        gta_bullet *b = &w->b[i];
        long ox, oy;
        int bx, by, g, pi, ci, hit_pl;

        if (!b->alive)
            continue;
        w->blast_by = b->owner < 0 ? -1 - b->owner : -1;
        /* a player's shot pays into HIS score (and his wanted level) */
        sc = (b->owner < 0 && b->owner >= -GTA_WEAPONS_TARGETS
              && w->scores[-1 - b->owner]) ? w->scores[-1 - b->owner] : sc0;
        ox = b->x; oy = b->y;
        b->x += (long)gta_sin(b->heading) * GTA_SPEED_Q14(b->speed);
        b->y -= (long)gta_cos(b->heading) * GTA_SPEED_Q14(b->speed);
        /* THE ACCELERATION, after the step, as the original does it. */
        if (b->kind == GTA_PROJ_ROCKET && b->speed < GTA_ROCKET_SPEED_MAX)
            b->speed += 3;
        else if (b->kind == GTA_PROJ_FLAME && b->speed < 7)
            b->speed += 2;

        bx = (int)(b->x >> 21); by = (int)(b->y >> 21);
        if (bx < 1 || bx > 254 || by < 1 || by > 254) {
            b->alive = 0;
            w->stat_expired++;
            continue;
        }

        /* A FENCE, A RAILING OR A DOOR stops it before anything behind it
         * can be hit - the original's flat-face test (the original's routine), where
         * most flat faces stop a shot and a short list lets it through. */
        if (gta_nav_shot_cross(nav, b->layer, ox, oy, b->x, b->y)) {
            if (b->kind == GTA_PROJ_ROCKET)
                gta_weapons_explode(w, ox, oy, b->layer, peds, tr, sc,
                                    b->owner < 0);
            else if (b->kind == GTA_PROJ_BULLET)
                splat(w, ox, oy, b->layer);
            printf("gta: shot %d stopped by a flat face at (%ld,%ld)\n",
                   i, b->x >> 16, b->y >> 16);
            b->alive = 0;
            w->stat_wall++;
            continue;
        }

        /* THE GRACE TICKS of a shot fired on the run skip the man who fired
         * it - not a CAR he is standing beside: "gdy stoje z boku auta i
         * strzelam to naboje wylatuja za autem". With a car under the shot
         * the tests below run, grace or not. */
        if (b->grace > 0 &&
            (car_at(tr, t, ox + ((b->x - ox) >> 1), oy + ((b->y - oy) >> 1),
                    b->layer) >= 0 ||
             car_at(tr, t, b->x, b->y, b->layer) >= 0))
            b->grace = 0;
        if (b->grace > 0) {
            b->grace--;
        } else if (b->kind != GTA_PROJ_FLAME &&
                   (hit_pl = shot_on_player(w, b, ox, oy)) >= 0) {
            /* AN AI SHOT ON THE PLAYER - a policeman's - or, with more
             * than one, a player's on another. On foot it is a hit on him;
             * in a car it is a hit on the car (+5, the original's). A
             * rocket bursts. */
            if (w->pl_in_car[hit_pl]) w->pl_hit_car[hit_pl]++;
            else {
                w->pl_hit_bullets[hit_pl]++;
                w->pl_hit_dmg[hit_pl] += b->owner < 0
                    ? gta_weapons_mp_damage(b->weapon) : 10;
            }
            w->pl_last_by[hit_pl] = b->owner < 0 ? -1 - b->owner : -1;
            w->blast_by = b->owner < 0 ? -1 - b->owner : -1;
            if (b->kind == GTA_PROJ_ROCKET)
                gta_weapons_explode(w, b->x, b->y, b->layer, peds, tr, sc,
                                    b->owner < 0);
            else
                splat(w, b->x, b->y, b->layer);
            b->alive = 0;
            continue;
        } else if (w->pk && gta_pickups_open_at(w->pk, b->x, b->y, b->layer, 12)) {
            /* A CRATE: the original's object test comes before the peds,
             * and only a crate stops a shot. A rocket still bursts. */
            w->stat_crate++;
            if (b->kind == GTA_PROJ_ROCKET)
                gta_weapons_explode(w, b->x, b->y, b->layer, peds, tr, sc,
                                    b->owner < 0);
            b->alive = 0;
            continue;
        } else if (b->kind == GTA_PROJ_FLAME) {
            /* A PUFF DOES NOT STOP ON PEOPLE. It sets alight everybody it
             * passes through and carries on; only a car ends it. */
            int guard = 0;
            while (guard++ < GTA_MAX_PEDS) {
                pi = gta_peds_hit_segment(peds, ox, oy, b->heading,
                                          b->speed / 2 + 2, 2, b->layer,
                                          b->owner);
                if (pi < 0 || peds->p[pi].burn > 0)
                    break;
                gta_peds_burn(peds, pi, ox, oy);
                if (sc && b->owner < 0) {
                    gta_score_event(sc, gta_peds_score_type(peds, pi),
                                    GTA_SCORE_REASON_BURNED);
                    /* A man alight is a dead man in GTA_BURN_TICKS; the
                     * original reports the murder when he dies, and the
                     * only difference is a second and a half. */
                    gta_score_crime(sc, GTA_CRIME_MURDER);
                }
                printf("gta: flame caught ped %d\n", pi);
            }
            ci = car_at(tr, t, b->x, b->y, b->layer);
            if (ci >= 0 && !tr->cars[ci].invuln) {
                tr->cars[ci].damage += 15;
                if (b->owner < 0) tr->cars[ci].culprit = 1;
                tr->cars[ci].dmg_bits |= 1UL << gta_car_panel_delta(
                    &t->cars[tr->cars[ci].model], tr->cars[ci].x,
                    tr->cars[ci].y, tr->cars[ci].face, b->x, b->y);
                if (sc && b->owner < 0) {
                    gta_score_add(sc, 10);
                    gta_score_crime(sc, GTA_CRIME_FIREARM);
                    /* AND A POLICE CAR IS A HEAD ON ITS OWN. The original
                     * forces the level to 1 when a bullet lands on a
                     * model-4 car, whatever the heat says
                     * as the original does. */
                    if (tr->cars[ci].model == GTA_COP_MODEL)
                        gta_score_force_level(sc, 1);
                }
                b->alive = 0;
                w->stat_car++;
                continue;
            }
        } else {
            /* THE PEDESTRIANS FIRST: the original's box reaches from where
             * the projectile was to a step beyond where it is. */
            pi = gta_peds_hit_segment(peds, ox, oy, b->heading,
                                      b->speed / 2 + 2, 1, b->layer,
                                      b->owner);
            if (pi >= 0) {
                if (b->kind == GTA_PROJ_ROCKET) {
                    gta_weapons_explode(w, b->x, b->y, b->layer, peds, tr, sc,
                            b->owner < 0);
                    printf("gta: rocket burst on ped %d at (%ld,%ld)\n", pi,
                           b->x >> 16, b->y >> 16);
                } else {
                    gta_peds_shoot(peds, pi, b->heading);
                    splat(w, peds->p[pi].x, peds->p[pi].y, b->layer);
                    if (sc && b->owner < 0) {
                        gta_score_event(sc, gta_peds_score_type(peds, pi),
                                        GTA_SCORE_REASON_SHOT);
                        gta_score_crime(sc, GTA_CRIME_MURDER);
                    }
                    printf("gta: bullet %d hit ped %d at (%ld,%ld) from %s\n",
                           i, pi, peds->p[pi].x >> 16, peds->p[pi].y >> 16,
                           peds->p[pi].shot == 2 ? "behind" : "the front");
                }
                b->alive = 0;
                w->stat_ped++;
                continue;
            }
            /* THEN THE CARS. A bullet adds five and is spent; a rocket
             * writes the car off and bursts. Neither pushes it. Tested
             * half way along the step as well: a shot fired from right
             * beside a car crossed its whole width in one step. */
            ci = car_at(tr, t, ox + ((b->x - ox) >> 1), oy + ((b->y - oy) >> 1),
                        b->layer);
            if (ci < 0)
                ci = car_at(tr, t, b->x, b->y, b->layer);
            if (ci >= 0) {
                if (b->kind == GTA_PROJ_ROCKET) {
                    tr->cars[ci].damage = GTA_CAR_WRECKED;
                    tr->cars[ci].dmg_bits |= GTA_DELTA_DMG_MASK;
                    tr->cars[ci].culprit = (unsigned char)(b->owner < 0);
                    /* the rocket's car goes up with the blast's, not after
                     * the long burn: GTA8.EXE blows it up the next frame */
                    if (tr->cars[ci].fuse == 0)
                        tr->cars[ci].fuse = GTA_BLAST_FUSE;
                    gta_weapons_explode(w, b->x, b->y, b->layer, peds, tr, sc,
                            b->owner < 0);
                    /* NO +100 FOR THE HIT. The original pays it only when
                     * the car survives the rocket (`car+0xf7 != 100` after
                     * the hit, WEAPONS.md) - which is only ever the tank;
                     * the wreck pays its own, once (wreck_sweep). */
                    if (sc && b->owner < 0) {
                        gta_score_crime(sc, GTA_CRIME_FIREARM);
                        if (tr->cars[ci].model == GTA_COP_MODEL)
                            gta_score_force_level(sc, 1);
                    }
                    printf("gta: rocket burst on car %d (model %d)\n", ci,
                           tr->cars[ci].model);
                } else if (!tr->cars[ci].invuln) {
                    tr->cars[ci].damage += gta_weapons_bullet_damage(
                            &t->cars[tr->cars[ci].model],
                            tr->cars[ci].damage);
                    if (b->owner < 0) tr->cars[ci].culprit = 1;
                    tr->cars[ci].dmg_bits |= 1UL << gta_car_panel_delta(
                        &t->cars[tr->cars[ci].model], tr->cars[ci].x,
                        tr->cars[ci].y, tr->cars[ci].face, b->x, b->y);
                    splat(w, b->x, b->y, b->layer);
                    if (sc && b->owner < 0) {
                        gta_score_add(sc, 10);
                        gta_score_crime(sc, GTA_CRIME_FIREARM);
                        /* A POLICE CAR IS A HEAD ON ITS OWN - see the
                         * shotgun branch above. Every way of putting a
                         * bullet into a car goes through one of these
                         * three, and the rule belongs on all of them. */
                        if (tr->cars[ci].model == GTA_COP_MODEL)
                            gta_score_force_level(sc, 1);
                    }
                    printf("gta: bullet %d hit car %d (model %d) at (%ld,%ld),"
                           " damage %d, panels %04lx\n", i, ci,
                           tr->cars[ci].model, b->x >> 16, b->y >> 16,
                           tr->cars[ci].damage, tr->cars[ci].dmg_bits);
                }
                b->alive = 0;
                w->stat_car++;
                continue;
            }
        }

        /* THEN THE BLOCK UNDER IT: a building wall or water stops anything.
         * The original also drops a shot silently at a kerb or slope edge;
         * the port has no edge table yet, so it flies over those. */
        g = gta_nav_ground(gta_nav_at_m(nav, bx, by, b->layer));
        if (g == GTA_GROUND_BUILDING || g == GTA_GROUND_WATER) {
            if (b->kind == GTA_PROJ_ROCKET) {
                gta_weapons_explode(w, b->x, b->y, b->layer, peds, tr, sc, b->owner < 0);
                printf("gta: rocket burst on %s at block (%d,%d,%d)\n",
                       g == GTA_GROUND_WATER ? "water" : "a wall",
                       bx, by, b->layer);
                /* AND THE FIRE IT LEAVES: ONE, on the ground a step back
                 * along the rocket's line, burning about 22 s - measured in
                 * GTA8.EXE (Payphone City's M6B_PROBES, tank and rocket
                 * alike). The port lit three for 5 s. */
                if (g == GTA_GROUND_BUILDING) {
                    long fx = ox - (((long)gta_sin(b->heading)) << 2) * 10;
                    long fy = oy + (((long)gta_cos(b->heading)) << 2) * 10;
                    fire_light(w, fx, fy, b->layer, GTA_WALL_FIRE_TICKS);
                }
            } else if (b->kind == GTA_PROJ_BULLET) {
                splat(w, b->x, b->y, b->layer);
                printf("gta: bullet %d hit %s at (%ld,%ld) block (%d,%d,%d)\n",
                       i, g == GTA_GROUND_WATER ? "water" : "a wall",
                       b->x >> 16, b->y >> 16, bx, by, b->layer);
            }
            b->alive = 0;
            w->stat_wall++;
            continue;
        }

        /* AGEING. The flame counts frames and dies on the eleventh; a bullet
         * counts ticks; a rocket counts nothing and flies until it hits. */
        if (b->kind == GTA_PROJ_FLAME) {
            if (++b->frame > GTA_FLAME_FRAMES) {
                b->alive = 0;
                w->stat_expired++;
            }
        } else if (b->kind == GTA_PROJ_ROCKET) {
            if (++b->frame > 3)
                b->frame = 1;
        } else if (b->life > 0 && --b->life <= 0) {
            b->alive = 0;
            w->stat_expired++;
        }
    }
}

void gta_weapons_draw_ground(const gta_weapons *w, gta_view *v)
{
    int i;
    if (w->spr_splat < 0)
        return;
    for (i = 0; i < GTA_MAX_SPLATS; i++) {
        const gta_splat *s = &w->s[i];
        if (s->ticks > 0)
            gta_render_add_sprite(v, s->x, s->y, s->layer, s->layer,
                                  w->spr_splat, 0);
    }
}

void gta_weapons_draw_air(const gta_weapons *w, gta_view *v)
{
    int i;

    for (i = 0; i < GTA_MAX_BULLETS; i++) {
        const gta_bullet *b = &w->b[i];
        int spr, ang;
        if (!b->alive)
            continue;
        /* The rocket and the flame are drawn REVERSED - the art points back
         * along the flight - and the bullet along it. */
        switch (b->kind) {
        case GTA_PROJ_ROCKET:
            spr = w->spr_rocket < 0 ? -1 : w->spr_rocket + b->frame - 1;
            ang = (b->heading + 128) & 255;
            break;
        case GTA_PROJ_FLAME:
            spr = w->spr_flame < 0 ? -1 : w->spr_flame + b->frame - 1;
            ang = (b->heading + 128) & 255;
            break;
        default:
            spr = w->spr_bullet;
            ang = b->heading;
            break;
        }
        if (spr >= 0)
            gta_render_add_sprite(v, b->x, b->y, b->layer, b->layer, spr,
                                  (ang + GTA_SPRITE_ART_SOUTH) & 255);
    }

    /* THE EXPLOSION IS FOUR SPRITES, not one: a block-sized quadrant in each
     * corner, each with its own twelve frames further along the category. */
    if (w->spr_fire >= 0)
        for (i = 0; i < GTA_MAX_FIRES; i++) {
            const gta_fire *f = &w->f[i];
            if (f->ticks == 0) continue;
            gta_render_add_sprite(v, f->x, f->y, f->layer, f->layer,
                                  w->spr_fire + f->frame, 0);
        }

    if (w->spr_expl >= 0)
        for (i = 0; i < GTA_MAX_EXPLOSIONS; i++) {
            const gta_explosion *e = &w->x[i];
            int q;
            if (e->frame == 0)
                continue;
            for (q = 0; q < 4; q++) {
                long qx = e->x + ((q & 1) ? (16L << 16) : -(16L << 16));
                /* ...and one pixel short of a block apart DOWN the screen:
                 * the vertical squash rounds two halves that meet at 16 px
                 * a screen line apart, and the fireball had a dark line
                 * through its middle ("na wybuchach jest zawsze linia
                 * dziury", PROGRESS 241). */
                long qy = e->y + ((q & 2) ? (15L << 16) : -(15L << 16));
                /* ANGLE 0, NOT THE ART-SOUTH OFFSET. These four tile into
                 * one fireball, and half a turn puts each quarter in the
                 * opposite corner - which is exactly what the developer saw:
                 * "wybuch od bazooki jest na czterech rogach sprite zamiast
                 * w srodku". An explosion has no facing to convert. */
                gta_render_add_sprite(v, qx, qy, e->layer, e->layer,
                                      w->spr_expl + q * GTA_EXPL_FRAMES
                                      + e->frame - 1, 0);
            }
        }
}
