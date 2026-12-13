/* gta_mp.h - one player's state, so there can be more than one.
 *
 * MULTIPLAYER_PLAN.md phase M1. Everything that used to be a single global
 * or one of main()'s locals and belongs to A player lives here. gta_main.c
 * keeps its old names as macros onto `P_`, the player being simulated, so
 * the single-player code reads exactly as it did and player 0 plays exactly
 * as before; running a second player is pointing P_ at players[1].
 *
 * Portable C89, no floats, no Amiga headers. Licence: MIT (ours).
 */
#ifndef GTA_MP_H
#define GTA_MP_H

#include "gta_player.h"
#include "gta_vehphys.h"
#include "gta_weapon.h"
#include "gta_score.h"

#define GTA_MP_MAX 4            /* the plan's network ceiling; one screen is 2 */

typedef struct {
    gta_player body;            /* was `player` */
    gta_veh    veh;             /* the car he drives (main()'s `veh`) */
    gta_score  score;           /* score, multiplier, streak AND the wanted level */

    /* the file statics */
    int  health, armour, lives, burning, speed_up, drown;
    unsigned long veh_serial;
    int  veh_mission;
    long veh_z, veh_vz;
    int  veh_lift, veh_air;
    long veh_air_from;

    /* main()'s locals */
    int  walk_mode, in_car, enter_req;
    int  enter_anim, enter_step, enter_tick, enter_cop;
    int  enter_model, enter_face, enter_remap, enter_damage, enter_bike;
    int  enter_driver;
    int  vault, vault_pending, vault_step, vault_tick, vault_head, vault_hold;
    long vault_dx, vault_dy;
    int  slide, slide_tick, jump_req;
    int  fire_held, fire_cool, weapon;
    int  ammo[GTA_WEAPON_COUNT], ammo_sub[GTA_WEAPON_COUNT];
    int  inf_w, inf_ticks, inf_save_w, inf_save_ammo[GTA_WEAPON_COUNT];
    int  punch_left;
    long enter_cx, enter_cy, enter_x0, enter_y0, enter_dx, enter_dy;
    int  enter_a0, door_tick, busted_now, enter_walk_len, enter_walk_t;
    int  handbrake;

    /* the arrows and shift, as main()'s up/down/left/right/fast were */
    int  in_up, in_down, in_left, in_right, in_fast;

    /* the match: kills, deaths, ticks until he is back, ticks he cannot be
     * hurt after coming back */
    int  frags, deaths, respawn, immune;

    /* the leash: where he was before this tick, and how often it held him */
    long lp_x, lp_y, lv_x, lv_y, lv_ox, lv_oy;
    int  l_car;
    long leashed;
} gta_mp_player;

#define GTA_MP_RESPAWN_TICKS 100   /* 2 s dead before he is back */
#define GTA_MP_IMMUNE_TICKS  100   /* 2 s blinking and unhurt after */
#define GTA_MP_DMG_BULLET    10    /* a round on him, as a policeman's */

/* What a player starts a level with - the values main() and the statics
 * were initialised to. */
static void gta_mp_player_init(gta_mp_player *p)
{
    int k;
    char *b = (char *)p;
    for (k = 0; k < (int)sizeof *p; k++)
        b[k] = 0;
    p->health = 100;
    p->lives = 4;
    p->walk_mode = 1;
    p->enter_remap = -1;
    p->door_tick = -1;
    p->weapon = GTA_WEAPON_PISTOL;
    p->ammo[1] = GTA_AMMO_PISTOL;
    p->ammo[2] = GTA_AMMO_MG;
    p->ammo[3] = GTA_AMMO_ROCKET;
    p->ammo[4] = GTA_AMMO_FLAME;
    p->ammo_sub[2] = GTA_AMMO_PER_UNIT;
    p->ammo_sub[4] = GTA_AMMO_PER_UNIT;
}

#endif
