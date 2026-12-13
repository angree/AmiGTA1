/* gta_hash.c - a checksum of the simulated state. See gta_hash.h.
 *
 * FNV-1a, 32 bits, over explicit fields. Each field goes in as a 32-bit two's
 * complement value, low byte first, whatever the machine's `long` and byte
 * order are. What is hashed is what the SIMULATION reads next tick: positions,
 * speeds, headings, timers, health, ammo, the generators' states. Statistics
 * counters (stat_*), profiling clocks and pointers are left out on purpose:
 * they either do not steer the game or are different on every machine by
 * nature.
 *
 * Portable C89, no floats, no Amiga headers. Licence: MIT (ours).
 */
#include "gta_hash.h"

int gta_hash_every = 0;

#define FNV_BASIS 2166136261UL
#define FNV_PRIME 16777619UL
#define M32       0xFFFFFFFFUL

static unsigned long h_put(unsigned long h, long v)
{
    unsigned long u = (unsigned long)v & M32;
    int k;
    for (k = 0; k < 4; k++) {
        h ^= u & 0xFFUL;
        h = (h * FNV_PRIME) & M32;
        u >>= 8;
    }
    return h;
}

#define H(v) (h = h_put(h, (long)(v)))

/* ---- players ------------------------------------------------------------ */

static unsigned long hash_veh(unsigned long h, const gta_veh *v)
{
    H(v->x); H(v->y); H(v->vx); H(v->vy);
    H(v->ang16); H(v->omega); H(v->steer16); H(v->accum);
    H(v->wall_stuck);
    H(v->safe_x); H(v->safe_y); H(v->safe_ox); H(v->safe_oy);
    H(v->safe_ang); H(v->have_safe);
    H(v->hit_vx); H(v->hit_vy);
    H(v->ox); H(v->oy);
    H(v->model); H(v->remap); H(v->model_id);
    H(v->damage); H(v->dmg_bits); H(v->fuse);
    H(v->skid); H(v->sliding);
    return h;
}

static unsigned long hash_score(unsigned long h, const gta_score *s)
{
    int k;
    H(s->score); H(s->multiplier); H(s->streak_type); H(s->streak_count);
    H(s->streak_timer); H(s->gouranga); H(s->kills);
    H(s->heat); H(s->level); H(s->no_police);
    for (k = 0; k < GTA_CRIME_COUNT; k++) {
        H(s->crimes[k]);
        H(s->total[k]);
    }
    return h;
}

static unsigned long hash_player(unsigned long h, const gta_mp_player *p)
{
    int k;
    const gta_player *b = &p->body;

    H(b->x); H(b->y); H(b->layer); H(b->angle);
    H(b->anim); H(b->frame); H(b->frame_tick);
    H(b->blocked_x); H(b->blocked_y); H(b->ground);

    h = hash_veh(h, &p->veh);
    h = hash_score(h, &p->score);

    H(p->health); H(p->armour); H(p->lives); H(p->burning);
    H(p->speed_up); H(p->drown);
    H(p->veh_serial); H(p->veh_mission);
    H(p->veh_z); H(p->veh_vz); H(p->veh_lift); H(p->veh_air);
    H(p->veh_air_from);

    H(p->walk_mode); H(p->in_car); H(p->enter_req);
    H(p->enter_anim); H(p->enter_step); H(p->enter_tick); H(p->enter_cop);
    H(p->enter_model); H(p->enter_face); H(p->enter_remap);
    H(p->enter_damage); H(p->enter_bike); H(p->enter_driver);
    H(p->vault); H(p->vault_pending); H(p->vault_step); H(p->vault_tick);
    H(p->vault_head); H(p->vault_hold);
    H(p->vault_dx); H(p->vault_dy);
    H(p->slide); H(p->slide_tick); H(p->jump_req);
    H(p->fire_held); H(p->fire_cool); H(p->weapon);
    for (k = 0; k < GTA_WEAPON_COUNT; k++) {
        H(p->ammo[k]); H(p->ammo_sub[k]); H(p->inf_save_ammo[k]);
    }
    H(p->inf_w); H(p->inf_ticks); H(p->inf_save_w);
    H(p->punch_left);
    H(p->enter_cx); H(p->enter_cy); H(p->enter_x0); H(p->enter_y0);
    H(p->enter_dx); H(p->enter_dy);
    H(p->enter_a0); H(p->door_tick); H(p->busted_now);
    H(p->enter_walk_len); H(p->enter_walk_t);
    H(p->handbrake);
    return h;
}

/* ---- the fleet ---------------------------------------------------------- */

static unsigned long hash_car(unsigned long h, const gta_car *c)
{
    int k;
    H(c->x); H(c->y); H(c->layer); H(c->angle); H(c->model); H(c->remap);
    H(c->speed); H(c->top); H(c->accel); H(c->brake); H(c->face);
    H(c->turn); H(c->turn_accum); H(c->turn_from); H(c->turn_frac);
    H(c->since_turn);
    H(c->slide_pos); H(c->slide_serial); H(c->slide_ang); H(c->slide_left);
    H(c->slide_dir);
    H(c->turn_radius); H(c->arc_cx); H(c->arc_cy); H(c->arc_s);
    H(c->arc_len); H(c->arc_line);
    H(c->damage); H(c->dmg_bits); H(c->fuse);
    H(c->ram_cool); H(c->hit_latch); H(c->invuln); H(c->culprit);
    H(c->locked); H(c->mdest_on); H(c->arrived); H(c->svc);
    H(c->hunt); H(c->hunt_fuse); H(c->abandoned); H(c->driver);
    H(c->wrecked); H(c->cop);
    H(c->cop_re); H(c->cop_dest_x); H(c->cop_dest_y); H(c->cop_wait);
    H(c->uturn_cool); H(c->swap_wait); H(c->swap); H(c->swap_ticks);
    H(c->honk); H(c->honk_pat);
    H(c->knock); H(c->recover); H(c->kvx); H(c->kvy); H(c->komega);
    H(c->face16);
    H(c->odo); H(c->in_cross); H(c->turn_lock);
    H(c->lane_off); H(c->lane_dir); H(c->lane_target);
    H(c->path_n); H(c->path_i); H(c->dest_x); H(c->dest_y);
    H(c->want_route); H(c->route_cool);
    H(c->tx); H(c->ty); H(c->wait); H(c->reverse); H(c->at_light);
    H(c->hold); H(c->done);
    H(c->serial); H(c->mission); H(c->still); H(c->cruise);
    for (k = 0; k < c->path_n && k < GTA_ROUTE_MAX; k++) {
        H(c->path[k].x); H(c->path[k].y);
    }
    return h;
}

static unsigned long hash_fleet(const gta_traffic *tr)
{
    unsigned long h = FNV_BASIS;
    int i;
    if (!tr)
        return h;
    H(tr->n); H(tr->spawn_wait); H(tr->tick); H(tr->fleet_cap);
    H(tr->next_serial);
    H(tr->wanted); H(tr->wanted_in_car);
    H(tr->cop_countdown); H(tr->cop_spawn_cool);
    H(tr->goal_on); H(tr->goal_x); H(tr->goal_y);
    H(tr->rb_zone); H(tr->rb_timer); H(tr->rb_check); H(tr->rb_cop_n);
    H(tr->yell_req);
    for (i = 0; i < tr->n && i < GTA_MAX_CARS; i++)
        h = hash_car(h, &tr->cars[i]);
    return h;
}

/* ---- people ------------------------------------------------------------- */

static unsigned long hash_peds(const gta_peds *ps)
{
    unsigned long h = FNV_BASIS;
    int i;
    if (!ps)
        return h;
    H(ps->next_ped_serial); H(ps->made); H(ps->kr_leader);
    H(ps->gait_wheel); H(ps->spawn_edge); H(ps->spawn_dir);
    H(ps->remap_next); H(ps->fidget); H(ps->spawned_since_retire);
    H(ps->punch_wheel); H(ps->panic_n); H(ps->cross_rr);
    H(ps->cop_shoot); H(ps->gang_aim); H(ps->gang_side);
    for (i = 0; i < GTA_MAX_PEDS; i++) {
        const gta_ped *p = &ps->p[i];
        H(p->alive);
        if (!p->alive)
            continue;
        H(p->x); H(p->y); H(p->layer); H(p->angle);
        H(p->frame); H(p->frame_tick); H(p->remap); H(p->mode);
        H(p->serial); H(p->mission); H(p->hunt_pl);
        H(p->gang); H(p->gang_cool);
        H(p->sub); H(p->speed); H(p->timer); H(p->wobble);
        H(p->tx); H(p->ty); H(p->gx); H(p->gy);
        H(p->stuck); H(p->dodge); H(p->dodge_side);
        H(p->offscreen); H(p->flee_aim);
        H(p->down); H(p->corpse); H(p->pull); H(p->pull_tick);
        H(p->shot); H(p->shot_step); H(p->shot_tick);
        H(p->fall); H(p->panic); H(p->burn); H(p->burn_tick);
        H(p->cop); H(p->weapon); H(p->arrest); H(p->cop_cool);
        H(p->arrest_wait); H(p->shoot_req); H(p->execute); H(p->post);
        H(p->exit_wait); H(p->pulling);
        H(p->ai); H(p->krishna); H(p->follow); H(p->owed);
    }
    return h;
}

/* ---- bullets, fires, blasts --------------------------------------------- */

static unsigned long hash_weapons(const gta_weapons *w)
{
    unsigned long h = FNV_BASIS;
    int i;
    if (!w)
        return h;
    for (i = 0; i < GTA_MAX_BULLETS; i++) {
        const gta_bullet *b = &w->b[i];
        H(b->alive);
        if (!b->alive)
            continue;
        H(b->x); H(b->y); H(b->layer); H(b->heading); H(b->kind);
        H(b->speed); H(b->frame); H(b->life); H(b->owner); H(b->grace);
    }
    for (i = 0; i < GTA_MAX_FIRES; i++) {
        const gta_fire *f = &w->f[i];
        H(f->ticks);
        if (!f->ticks)
            continue;
        H(f->x); H(f->y); H(f->layer); H(f->frame); H(f->frame_tick);
    }
    for (i = 0; i < GTA_MAX_EXPLOSIONS; i++) {
        const gta_explosion *x = &w->x[i];
        H(x->frame);
        if (!x->frame)
            continue;
        H(x->x); H(x->y); H(x->layer); H(x->tick);
    }
    for (i = 0; i < GTA_MAX_SPLATS; i++) {
        const gta_splat *s = &w->s[i];
        H(s->ticks);
        if (!s->ticks)
            continue;
        H(s->x); H(s->y); H(s->layer);
    }
    H(w->splat_next); H(w->gf_acc); H(w->gf);
    return h;
}

static unsigned long hash_pickups(const gta_pickups *pk)
{
    unsigned long h = FNV_BASIS;
    int i;
    if (!pk)
        return h;
    H(pk->n);
    for (i = 0; i < pk->n && i < GTA_MAX_PICKUPS; i++) {
        const gta_pickup *p = &pk->p[i];
        H(p->x); H(p->y); H(p->layer); H(p->kind); H(p->amount);
        H(p->state);
    }
    return h;
}

static unsigned long hash_trains(const gta_trains *ts)
{
    unsigned long h = FNV_BASIS;
    int i;
    if (!ts)
        return h;
    H(ts->n); H(ts->half); H(ts->pl_on); H(ts->pl_hit);
    for (i = 0; i < ts->n && i < GTA_TRAIN_MAX; i++) {
        const gta_train *t = &ts->t[i];
        H(t->type); H(t->loop); H(t->state); H(t->after_brake);
        H(t->sub); H(t->sub_first); H(t->control); H(t->sense);
        H(t->door); H(t->wrecked);
        H(t->speed); H(t->max); H(t->wait); H(t->drop);
        H(t->cur_st); H(t->next_st); H(t->last_st_node);
        H(t->s); H(t->lead_node);
    }
    for (i = 0; i < ts->n_st && i < GTA_STATION_MAX; i++)
        H(ts->st_busy[i]);
    return h;
}

static unsigned long hash_service(const gta_service *sv)
{
    unsigned long h = FNV_BASIS;
    int i, k;
    if (!sv)
        return h;
    H(sv->half);
    for (i = 0; i < GTA_AMB_MAX; i++) {
        const gta_amb *a = &sv->a[i];
        H(a->car); H(a->medic); H(a->n); H(a->cur);
        H(a->state); H(a->timer);
        for (k = 0; k < a->n && k < GTA_AMB_BODIES; k++) {
            H(a->vser[k]); H(a->vx[k]); H(a->vy[k]);
        }
    }
    for (i = 0; i < GTA_ENGINE_MAX; i++) {
        const gta_engine *e = &sv->e[i];
        H(e->car); H(e->fire); H(e->fx); H(e->fy); H(e->layer);
        H(e->state); H(e->timer); H(e->life); H(e->cannon);
    }
    for (i = 0; i < GTA_MAX_FIRES; i++)
        H(sv->fire_taken[i]);
    return h;
}

static unsigned long hash_mission(const gta_script *sc)
{
    unsigned long h = FNV_BASIS;
    int i;
    if (!sc)
        return h;
    H(sc->half); H(sc->n_started); H(sc->n_ended); H(sc->n_steps);
    H(sc->n_rearmed); H(sc->n_disabled); H(sc->n_enabled);
    H(sc->phone_ringing); H(sc->phone_cool); H(sc->n_answered);
    H(sc->n_resprays); H(sc->bomb_cost);
    H(sc->chopper_x); H(sc->chopper_y);
    H(sc->n_phones); H(sc->n_mcars); H(sc->n_drops);
    for (i = 0; i < GTA_MAX_PROC; i++) {
        const gta_proc *p = &sc->proc[i];
        H(p->cmd);
        if (p->cmd < 0)
            continue;
        H(p->trigger); H(p->count); H(p->count2); H(p->fresh);
        H(p->parent); H(p->keep); H(p->kick_slot);
    }
    return h;
}

static unsigned long hash_rng(const gta_traffic *tr, const gta_peds *ps)
{
    unsigned long h = FNV_BASIS;
    if (tr) {
        H(tr->seed);
        H(tr->honk_rng);
    }
    if (ps)
        H(ps->rng);
    H(gta_trains_rng_state());
    return h;
}

/* ---- the whole ---------------------------------------------------------- */

void gta_hash_state(gta_hash_result *out,
                    const gta_mp_player *pl, int n_players,
                    const gta_traffic *tr, const gta_peds *ps,
                    const gta_weapons *w, const gta_pickups *pk,
                    const gta_trains *trn, const gta_service *sv,
                    const gta_script *sc)
{
    unsigned long h = FNV_BASIS;
    int i;

    for (i = 0; pl && i < n_players && i < GTA_MP_MAX; i++)
        h = hash_player(h, &pl[i]);
    out->part[GTA_HASH_PLAYERS] = h;
    out->part[GTA_HASH_CARS]    = hash_fleet(tr);
    out->part[GTA_HASH_PEDS]    = hash_peds(ps);
    out->part[GTA_HASH_WEAPONS] = hash_weapons(w);
    out->part[GTA_HASH_PICKUPS] = hash_pickups(pk);
    out->part[GTA_HASH_TRAINS]  = hash_trains(trn);
    out->part[GTA_HASH_SERVICE] = hash_service(sv);
    out->part[GTA_HASH_MISSION] = hash_mission(sc);
    out->part[GTA_HASH_RNG]     = hash_rng(tr, ps);

    h = FNV_BASIS;
    for (i = 0; i < GTA_HASH_PARTS; i++)
        H(out->part[i]);
    out->all = h;
}

/* The log lines are built by hand: this file is C89 and has to build on the
 * host too, where snprintf is not C89 (gta_peds.c does the same), and
 * sprintf is broken on the Amiga's libc. */
typedef struct { char *p, *end; } ln_buf;

static void ln_str(ln_buf *b, const char *s)
{
    while (*s && b->p < b->end)
        *b->p++ = *s++;
}

static void ln_udec(ln_buf *b, unsigned long u)
{
    char t[12];
    int n = 0;
    do { t[n++] = (char)('0' + (int)(u % 10UL)); u /= 10UL; } while (u && n < 11);
    while (n > 0 && b->p < b->end)
        *b->p++ = t[--n];
}

static void ln_dec(ln_buf *b, long v)
{
    if (v < 0 && b->p < b->end)
        *b->p++ = '-';
    ln_udec(b, v < 0 ? 0UL - (unsigned long)v : (unsigned long)v);
}

static void ln_hex(ln_buf *b, unsigned long v)
{
    int k;
    for (k = 28; k >= 0 && b->p < b->end; k -= 4)
        *b->p++ = "0123456789abcdef"[(v >> k) & 15UL];
}

void gta_hash_tick(long tick,
                   const gta_mp_player *pl, int n_players,
                   const gta_traffic *tr, const gta_peds *ps,
                   const gta_weapons *w, const gta_pickups *pk,
                   const gta_trains *trn, const gta_service *sv,
                   const gta_script *sc,
                   void (*log)(const char *line))
{
    static const char tag[GTA_HASH_PARTS] = { 'P', 'C', 'D', 'W', 'K', 'T',
                                              'S', 'M', 'R' };
    gta_hash_result r;
    char ln[200];
    ln_buf b;
    int k;
    long every = gta_hash_every < 0 ? -(long)gta_hash_every : gta_hash_every;

    if (every == 0 || tick % every != 0 || !log)
        return;
    gta_hash_state(&r, pl, n_players, tr, ps, w, pk, trn, sv, sc);
    b.p = ln; b.end = ln + sizeof ln - 1;
    ln_str(&b, "gta: hash tick "); ln_dec(&b, tick);
    ln_str(&b, " "); ln_hex(&b, r.all);
    for (k = 0; k < GTA_HASH_PARTS; k++) {
        char t2[3];
        t2[0] = ' '; t2[1] = tag[k]; t2[2] = 0;
        ln_str(&b, t2);
        ln_hex(&b, r.part[k]);
    }
    *b.p = 0;
    log(ln);
    /* `hash -<n>`: the same line plus one per car and per live ped, so two
     * runs that disagree can be diffed down to the object. */
    if (gta_hash_every < 0) {
        int i;
        for (i = 0; tr && i < tr->n && i < GTA_MAX_CARS; i++) {
            const gta_car *c = &tr->cars[i];
            b.p = ln;
            ln_str(&b, "gta: hash car "); ln_dec(&b, tick);
            ln_str(&b, " "); ln_dec(&b, i);
            ln_str(&b, " ser "); ln_udec(&b, c->serial);
            ln_str(&b, " "); ln_hex(&b, hash_car(FNV_BASIS, c));
            ln_str(&b, " at "); ln_dec(&b, c->x);
            ln_str(&b, ","); ln_dec(&b, c->y);
            ln_str(&b, " face "); ln_dec(&b, c->face);
            ln_str(&b, " spd "); ln_dec(&b, c->speed);
            ln_str(&b, " knock "); ln_dec(&b, c->knock);
            ln_str(&b, " turn "); ln_dec(&b, c->turn);
            ln_str(&b, " path "); ln_dec(&b, c->path_i);
            ln_str(&b, "/"); ln_dec(&b, c->path_n);
            ln_str(&b, " hold "); ln_dec(&b, c->hold);
            *b.p = 0;
            log(ln);
        }
        for (i = 0; ps && i < GTA_MAX_PEDS; i++) {
            const gta_ped *p = &ps->p[i];
            if (!p->alive)
                continue;
            b.p = ln;
            ln_str(&b, "gta: hash ped "); ln_dec(&b, tick);
            ln_str(&b, " "); ln_dec(&b, i);
            ln_str(&b, " ser "); ln_udec(&b, p->serial);
            ln_str(&b, " at "); ln_dec(&b, p->x);
            ln_str(&b, ","); ln_dec(&b, p->y);
            ln_str(&b, " ang "); ln_dec(&b, p->angle);
            ln_str(&b, " mode "); ln_dec(&b, p->mode);
            ln_str(&b, " sub "); ln_dec(&b, p->sub);
            *b.p = 0;
            log(ln);
        }
    }
}
