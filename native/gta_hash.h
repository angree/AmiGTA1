/* gta_hash.h - a checksum of the simulated state, for the determinism test
 * (MULTIPLAYER_PLAN.md 5b, phase M5) and later the lockstep desync check.
 *
 * Every value is fed in EXPLICITLY, field by field, as a 32-bit two's
 * complement number, low byte first - never the raw bytes of a struct. So
 * padding, pointers, the size of `long` (4 on m68k and PPC, 8 on the 64-bit
 * host) and the byte order cannot enter it: the same state hashes the same on
 * every machine and every compiler.
 *
 * Off by default: `hash <n>` in opts.txt sets gta_hash_every, and the game
 * then logs one line every n simulation ticks:
 *
 *   gta: hash tick <t> <all> P<players> C<cars> D<peds> W<weapons>
 *        K<pickups> T<trains> S<services> M<mission> R<rngs>
 *
 * The sub-hashes say WHICH part of two runs differs first. `hash -<n>` adds
 * one line per car and per live ped ("gta: hash car ..." / "gta: hash ped
 * ...") to find the object.
 *
 * Portable C89, no floats, no Amiga headers. Licence: MIT (ours).
 */
#ifndef GTA_HASH_H
#define GTA_HASH_H

#include "gta_mp.h"
#include "gta_traffic.h"
#include "gta_peds.h"
#include "gta_weapon.h"
#include "gta_pickup.h"
#include "gta_train.h"
#include "gta_service.h"
#include "gta_script.h"

/* 0 = off (the default). Set from opts.txt `hash <n>`; negative = detail. */
extern int gta_hash_every;

enum {
    GTA_HASH_PLAYERS, GTA_HASH_CARS, GTA_HASH_PEDS, GTA_HASH_WEAPONS,
    GTA_HASH_PICKUPS, GTA_HASH_TRAINS, GTA_HASH_SERVICE, GTA_HASH_MISSION,
    GTA_HASH_RNG, GTA_HASH_PARTS
};

typedef struct {
    unsigned long all;
    unsigned long part[GTA_HASH_PARTS];
} gta_hash_result;

/* The whole state, into `out`. Any pointer may be 0 (that part hashes as
 * empty). */
void gta_hash_state(gta_hash_result *out,
                    const gta_mp_player *pl, int n_players,
                    const gta_traffic *tr, const gta_peds *ps,
                    const gta_weapons *w, const gta_pickups *pk,
                    const gta_trains *trn, const gta_service *sv,
                    const gta_script *sc);

/* The per-tick hook: when gta_hash_every is set and `tick` is a multiple of
 * it, hashes the state and hands the log line to `log`. */
void gta_hash_tick(long tick,
                   const gta_mp_player *pl, int n_players,
                   const gta_traffic *tr, const gta_peds *ps,
                   const gta_weapons *w, const gta_pickups *pk,
                   const gta_trains *trn, const gta_service *sv,
                   const gta_script *sc,
                   void (*log)(const char *line));

#endif
